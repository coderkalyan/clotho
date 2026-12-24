#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Lower.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a design that ends via $finish and return its stdout. The simulation
// gets a process of its own (Subprocess.h explains why $finish cannot share
// the runner's); lowering here as well is what reports a broken source.
std::string run_capture_finish(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return test::run_design_subprocess(source);
}

std::string lower_error(std::string_view source) {
    const LowerResult r = lower_text(source);
    return r.ok ? std::string{} : r.diagnostic_text();
}

} // namespace

// -- Nonblocking intra-assignment event / repeat (`x <= @e y`, LRM 9.4.5) --
//
// The RHS is sampled now; the store lands after N occurrences of the trigger
// edge, committed in that edge instant's NBA region. All pinned against iverilog.

// A multi-signal trigger inside a module instantiated TWICE. A dense trigger id
// is a per-instance id (a record field) while twin instances share
// the emitted code, so the id list the record registers on -- and is removed from
// -- has to be built per instance. It lives in the record's own tail for exactly
// this reason; a compile-time constant global would bake u0's ids into u1. Each
// instance must respond only to its own triggers. Verified against iverilog 13.
TEST_CASE("nonblocking intra-assignment multi-signal trigger in twin instances") {
    constexpr std::string_view src = R"(
        module sub(input logic a, input logic b, output logic [7:0] o);
            initial begin
                o = 0;
                #1 o <= @(posedge a or posedge b) 8'h9e;
            end
        endmodule
        module m;
            logic a0 = 0, b0 = 0, a1 = 0, b1 = 0;
            logic [7:0] o0, o1;
            sub u0(a0, b0, o0);
            sub u1(a1, b1, o1);
            initial begin
                #2 a0 = 1;
                #1 $display("t=%0t o0=%h o1=%h", $time, o0, o1);
                #1 b1 = 1;
                #1 $display("t=%0t o0=%h o1=%h", $time, o0, o1);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "t=3 o0=9e o1=00\nt=5 o0=9e o1=9e\n");
}

// A whole real / shortreal target rides the same narrow deferred record as an
// integral scalar (the IEEE pattern via intra_pack_mm). Delay form only; the
// event form on a real is still a documented gap. Checked vs iverilog.
TEST_CASE("nonblocking intra-delay to a real target") {
    constexpr std::string_view src = R"(
        module m;
            real r, q;
            initial begin
                r <= #2 1.5;
                q <= #1 3.25;
                #3 $display("r=%g q=%g", r, q);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "r=1.5 q=3.25\n");
}

// A string / whole-array target with intra-assignment timing is not yet lowered
// (the string/array store paths need reordering across the suspend) and must
// fail loudly.
TEST_CASE("intra-assignment timing on a string target is rejected") {
    constexpr std::string_view src = R"(
        module m;
            string s, t;
            initial s = #5 t;
        endmodule)";
    CHECK(lower_error(src).find("string or array target") != std::string::npos);
}

// LRM 7.4.5: a write through an out-of-range index performs no operation. The arm
// must stage nothing at all -- a record would otherwise carry a destination
// pointer past the end of the array that the NBA region dereferences
// unconditionally. Verified against iverilog 13.
TEST_CASE("nonblocking intra-delay to an out-of-range array element is a no-op") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] mem [0:3];
            int i;
            initial begin
                mem[0] = 8'h11; mem[1] = 8'h22; mem[2] = 8'h33; mem[3] = 8'h44;
                i = 9;
                mem[i] <= #5 8'hAB;
                #6 $display("t=%0t m0=%h m1=%h m2=%h m3=%h", $time, mem[0], mem[1], mem[2], mem[3]);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "t=6 m0=11 m1=22 m2=33 m3=44\n");
}

// A within-element part-select under a variable element index exercises the mask
// and the record-carried destination pointer together: only mem[1]'s low nibble
// clears. Verified against iverilog 13.
TEST_CASE("nonblocking intra-delay to a part-select of a variable-index array element") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] mem [0:2];
            int i;
            initial begin
                mem[0] = 8'hFF; mem[1] = 8'hFF; mem[2] = 8'hFF;
                i = 1;
                mem[i][3:0] <= #5 4'h0;
                i = 0;
                #6 $display("t=%0t m0=%h m1=%h m2=%h", $time, mem[0], mem[1], mem[2]);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "t=6 m0=ff m1=f0 m2=ff\n");
}

// -- Decomposing targets (docs/design/intra-assignment-timing.md, R1) ----------
//
// A target that names N places lowers to N deferred records over ONE sampled RHS
// and ONE evaluation of the delay / count (LRM 9.4.5: "the right-hand expression
// shall be evaluated before the delay"). Every case below mutates the RHS during
// the delay, so a second evaluation would show.

// A SELF-OVERLAPPING concatenation, `{a, a[0]} <= #5 x`: two records land on one
// signal, and they must apply in leaf order so the answer matches the plain `<=`
// form exactly -- there is one answer to explain, not two. The records take
// consecutive seq stamps in walk order, which is what makes the whole-`a` write
// (later in the walk) win over the `a[0]` write. iverilog 13 gives 5 for both
// forms; so must clotho.
TEST_CASE("nonblocking intra-delay to a self-overlapping concatenation matches plain NBA") {
    constexpr std::string_view src = R"(
        module m;
            logic [3:0] a;
            logic [7:0] x;
            initial begin
                a = 4'h0; x = 8'hab;
                #1 {a, a[0]} <= #5 x;
                #6 $display("intra a=%h", a);
                a = 4'h0;
                #1 {a, a[0]} <= x;
                #1 $display("plain a=%h", a);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "intra a=5\nplain a=5\n");
}

// A whole unpacked STRUCT target: one sample of the source struct, one delay,
// one record per field. iverilog rejects unpacked structs outright, so the oracle
// is the hand-decomposed per-field form (`sp <= #5 rp; sq <= #5 rq;`), which is
// what the clause makes this equivalent to; that form prints the same two lines
// under iverilog 13.
TEST_CASE("nonblocking intra-delay to a whole unpacked struct target") {
    constexpr std::string_view src = R"(
        typedef struct { logic [3:0] p; logic [3:0] q; } s_t;
        module m;
            s_t s, r;
            initial begin
                s = '{4'h0, 4'h0};
                r = '{4'h1, 4'h2};
                #1 s <= #5 r;
                r = '{4'h9, 4'h9};
                #4 $display("t=%0t p=%h q=%h", $time, s.p, s.q);
                #2 $display("t=%0t p=%h q=%h", $time, s.p, s.q);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "t=5 p=0 q=0\nt=7 p=1 q=2\n");
}

// -- Shapes that must STILL fail loudly ---------------------------------------

// LRM 9.4.5 with a NAMED EVENT as the control: `x <= @e v` samples v now and updates
// x in the NBA region of the instant `e` is triggered. An event wakes through its
// object, not a signal edge, so the record has to be counted down by `-> e` itself;
// it used to be registered on a signal trigger nothing ever fired, and the update was
// silently lost (the posedge, `#d` and blocking `= @e` forms all worked). Checks are
// made a time step after the trigger. Oracle: iverilog 13 on each design, except the
// last subcase, whose oracle is LRM 4.9.4 (and Verilator): iverilog applies the update
// in the active region, contrary to the clause.
TEST_CASE("nonblocking intra-assignment on a named event updates when it is triggered") {
    SUBCASE("whole variable, @e and @(e)") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] x, y; event e;
                initial begin
                    x <= @e 4'd1;
                    y <= @(e) 4'd2;
                    #1 -> e;
                    #1 $display("x=%0d y=%0d", x, y);
                    $finish;
                end
            endmodule)") == "x=1 y=2\n");
    }
    SUBCASE("triggered from another process later") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] x; event e;
                initial x <= @e 4'd6;
                initial begin #3 -> e; #1 $display("x=%0d", x); $finish; end
            endmodule)") == "x=6\n");
    }
    SUBCASE("concatenation, part select and array element targets") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] a, b; bit [7:0] v; bit [7:0] mem [0:1]; event e;
                initial begin
                    {a, b} <= @e 8'hc5;
                    v[5:2] <= @e 4'hf;
                    mem[1] <= @(e) 8'h77;
                    #1 -> e;
                    #1 $display("a=%h b=%h v=%h m1=%h", a, b, v, mem[1]);
                    $finish;
                end
            endmodule)") == "a=c b=5 v=3c m1=77\n");
    }
    SUBCASE("each execution arms its own record") {
        CHECK(run_capture_finish(R"(
            module m;
                int n = 0; event e;
                initial begin
                    n <= @e 5;
                    #1 -> e;
                    #1 n <= @e 7;
                    #1 -> e;
                    #1 $display("n=%0d", n);
                    $finish;
                end
            endmodule)") == "n=7\n");
    }
    SUBCASE("repeat(n) counts occurrences of the event") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] x; event e;
                initial begin
                    x <= repeat (3) @e 4'd8;
                    #1 -> e; #1 -> e;
                    #1 $display("x=%0d", x);
                    #1 -> e;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=0\nx=8\n");
    }
    SUBCASE("an event list matures on the first listed event, once") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] x; event e, f;
                initial begin
                    x <= @(e or f) 4'd9;
                    #1 -> f;
                    #1 $display("x=%0d", x);
                    x <= @(e or f) 4'd4;
                    #1 -> e; -> f;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=9\nx=4\n");
    }
    SUBCASE("an event mixed with a signal edge in one list") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] x; event e; bit s;
                initial begin
                    x <= @(posedge s or e) 4'd5;
                    #1 -> e;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=5\n");
    }
    SUBCASE("the update lands in the NBA region, after the active region reads") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] x; event e;
                initial begin
                    x <= @e 4'd3;
                    #1;
                    -> e;
                    $display("same step x=%0d", x);
                    #1 $display("next step x=%0d", x);
                    $finish;
                end
            endmodule)") == "same step x=0\nnext step x=3\n");
    }
}

// LRM_NOTES note 51, second undecided case: two event-controlled updates whose events occur in
// the opposite order to their statements. 10.4.2 ("the order of the resulting updates ...
// shall be the same as the ordering of the execution") puts the update of the statement
// executed first first; 15.5.1 creates each update when its event occurs. Clotho applies
// 15.5.1: the update whose event occurred last is performed last. The answer used to
// depend on an unrelated plain write to the same signal, which acted as a barrier.
// Oracle: iverilog 13 applies each update at its occurrence and agrees on every design
// here that has no `#d` update; Verilator 5.050 does not support `repeat` event controls.
TEST_CASE("event-controlled updates commit in the order their events occurred") {
    SUBCASE("two updates, events in reverse order") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    #1 -> e2; -> e1;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
    }
    SUBCASE("events in statement order") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    #1 -> e1; -> e2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("array element, with and without a write to another element between the triggers") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] mem [4]; event e1, e2;
                initial begin
                    foreach (mem[k]) mem[k] = 0;
                    mem[1] <= @e1 8'd1;
                    mem[1] <= @e2 8'd2;
                    #1 -> e2; -> e1;
                    #1 $display("mem1=%0d", mem[1]);
                    $finish;
                end
            endmodule)") == "mem1=1\n");
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] mem [4]; event e1, e2;
                initial begin
                    foreach (mem[k]) mem[k] = 0;
                    mem[1] <= @e1 8'd1;
                    mem[1] <= @e2 8'd2;
                    #1 -> e2; mem[3] <= 8'd9; -> e1;
                    #1 $display("mem1=%0d mem3=%0d", mem[1], mem[3]);
                    $finish;
                end
            endmodule)") == "mem1=1 mem3=9\n");
    }
    SUBCASE("part-select, with and without a write to another bit between the triggers") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x[3:0] <= @e1 4'd1;
                    x[3:0] <= @e2 4'd2;
                    #1 -> e2; -> e1;
                    #1 $display("x=%h", x);
                    $finish;
                end
            endmodule)") == "x=01\n");
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x[3:0] <= @e1 4'd1;
                    x[3:0] <= @e2 4'd2;
                    #1 -> e2; x[7] <= 1'b1; -> e1;
                    #1 $display("x=%h", x);
                    $finish;
                end
            endmodule)") == "x=81\n");
    }
    SUBCASE("a concatenation: the leaves of one statement are released together") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [3:0] a = 0, b = 0; event e1, e2;
                initial begin
                    {a, b} <= @e1 8'h12;
                    {a, b} <= @e2 8'h34;
                    #1 -> e2; -> e1;
                    #1 $display("a=%h b=%h", a, b);
                    $finish;
                end
            endmodule)") == "a=1 b=2\n");
    }
    SUBCASE("repeat(2) matures on the second occurrence, after a single-count update") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= repeat (2) @e 8'd1;
                    x <= @e 8'd2;
                    #1 -> e; -> e;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
    }
    SUBCASE("edges raised by blocking stores") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; logic a = 0, b = 0;
                initial begin
                    x <= @(posedge a) 8'd1;
                    x <= @(posedge b) 8'd2;
                    #1 b = 1; a = 1;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
    }
    SUBCASE("edges raised by nonblocking updates committed in one pass") {
        // The update of `b` was executed first, so it commits first and releases first.
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; logic a = 0, b = 0;
                initial begin
                    x <= @(posedge a) 8'd1;
                    x <= @(posedge b) 8'd2;
                    #1 b <= 1; a <= 1;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
    }
}

// An edge control on a select or an expression of a signal occurs at the change of the signal,
// like the signal's own controls, so the updates that one change releases are performed in the
// order their statements were executed (docs/LRM_NOTES.md, note 51). A guard of what the
// documented rule says, not a claim the LRM makes. iverilog 13 notices the select a moment
// later and prints 10 for `w` and `v`.
TEST_CASE("an edge control on a select shares the moment of the signal's own") {
    SUBCASE("a bit-select, either statement order") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] c = 0, w = 0, u = 0;
                initial begin
                    w <= @(posedge c[0]) 8'd10;
                    w <= @(posedge c) 8'd20;
                    u <= @(posedge c) 8'd20;
                    u <= @(posedge c[0]) 8'd10;
                    #1 c = 1;
                    #1 $display("w=%0d u=%0d", w, u);
                    $finish;
                end
            endmodule)") == "w=20 u=10\n");
    }
    SUBCASE("an operator expression and a struct member") {
        CHECK(run_capture_finish(R"(
            module m;
                typedef struct packed { logic [3:0] hi; logic [3:0] lo; } s_t;
                logic [7:0] c = 0, w = 0, v = 0;
                s_t s = 0;
                initial begin
                    w <= @(posedge (c & 8'h01)) 8'd10;
                    w <= @(posedge c) 8'd20;
                    v <= @(posedge s.lo[0]) 8'd10;
                    v <= @(posedge s) 8'd20;
                    #1 c = 1; s = 8'h01;
                    #1 $display("w=%0d v=%0d", w, v);
                    $finish;
                end
            endmodule)") == "w=20 v=20\n");
    }
    SUBCASE("a hierarchical name of the signal is its own control and shares the moment") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] c = 0, w = 0, x = 0;
                initial begin
                    w <= @(posedge m.c) 8'd10;
                    w <= @(posedge c) 8'd20;
                    x <= @(posedge c) 8'd10;
                    x <= @(posedge m.c) 8'd20;
                    #1 c = 1;
                    #1 $display("w=%0d x=%0d", w, x);
                    $finish;
                end
            endmodule)") == "w=20 x=20\n");
    }
}

// The deferred record cannot encode a runtime-offset select of a vector wider than
// wide_dyn_select_bits (it stages through rt_wide_ins), so a plain NBA of that shape to a
// vector that also takes a timed one cannot be ordered against it and is refused. Listed
// in docs/TODO.md with the timed form of the same shape.
TEST_CASE("a plain NBA to a runtime-offset select of a very wide vector that takes a timed NBA") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            logic [511:0] v = 0; int i = 3; event e;
            initial begin
                v <= @e 512'd1;
                v[i] <= 1'b1;
            end
        endmodule)");
    CHECK(run.err.find("very wide vector that also takes a timed nonblocking assignment") != std::string::npos);
}

// `->> e` creates a nonblocking assign update event that triggers the event in the NBA
// region (15.5.1), and NBA updates are performed in the order their statements executed
// (4.6 b)). The pending chain was drained newest first, so two `->>` of one instant
// triggered their events in the reverse of that order, and the records they release
// committed that way round: `->> e2; ->> e1;` left the update of e2 last.
// Oracle: the clauses; iverilog 13 does not implement `->>`.
TEST_CASE("nonblocking event triggers occur in the order they executed") {
    SUBCASE("the second event first") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    #1 ->> e2; ->> e1;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
    }
    SUBCASE("statement order") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    #1 ->> e1; ->> e2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("three events") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2, e3;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    x <= @e3 8'd3;
                    #1 ->> e3; ->> e1; ->> e2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("a delayed trigger and an immediate one of the same instant") {
        // `->> #1 e1` is armed first and fires at t=1 (the wheel pends it before any
        // process runs); `->> e2` executes at t=1. The pending chain holds e1 then e2.
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    ->> #1 e1;
                    #1 ->> e2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
}
