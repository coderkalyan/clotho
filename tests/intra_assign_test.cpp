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

// -- Nonblocking intra-assignment delay (`x <= #d y`, LRM 9.4.5) --
//
// The process does not block: the RHS is sampled now and the update is committed
// in the NBA region of `now + d` (docs/design/intra-assignment-timing.md). All
// cases below are pinned against iverilog 13.

// Two updates to the same signal firing at the same instant commit in
// statement-execution order — last executed wins (LRM 10.4.2), not wheel-fire
// order. iverilog prints 2.
TEST_CASE("nonblocking intra-delay same-instant updates apply last-executed-wins") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] mm;
            initial begin
                mm = 0;
                mm <= #5 8'd1;   // executed first  -> fires at t=5
                #2;
                mm <= #3 8'd2;   // executed second -> also fires at t=5
            end
            initial begin #10; $display("m=%0d", mm); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "m=2\n");
}

// A compile-time `#0` lowers as a plain NBA, so a `#0` update and a plain NBA to
// the same signal in the same instant order by statement-execution order — last
// written wins (LRM 10.4.2), regardless of which carries the `#0`. iverilog: the
// plain `a <= 2` executes last, so a == 2.
TEST_CASE("nonblocking intra-delay #0 orders with plain NBAs by execution order") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a;
            initial begin a = 0; a <= #0 1; a <= 2; end
            initial begin #1; $display("a=%0d", a); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "a=2\n");
}

// -- Nonblocking intra-assignment event / repeat (`x <= @e y`, LRM 9.4.5) --
//
// The RHS is sampled now; the store lands after N occurrences of the trigger
// edge, committed in that edge instant's NBA region. All pinned against iverilog.

// Multiple arms before the first edge all sample now and all fire at that edge;
// last executed wins (LRM 10.4.2). A source change after sampling is ignored.
// iverilog: a == 9 (7 sampled at t=0, +2 from the last arm).
TEST_CASE("nonblocking intra-delay event samples now and orders same-edge arms") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a, s;
            logic       clk = 0;
            always #5 clk = ~clk;
            initial begin
                s = 8'd7;
                a <= @(posedge clk) s;
                a <= @(posedge clk) s + 1;
                a <= @(posedge clk) s + 2;
            end
            initial #1 s = 8'd99;
            initial begin #8; $display("a=%0d", a); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "a=9\n");
}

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

// ---------------------------------------------------------------------------------------
// Order of a timed nonblocking update against plain NBAs to the same signal, and against
// other timed updates.
//
// The rule (docs/LRM_NOTES.md, note 51; docs/design/intra-assignment-timing.md, "Order
// against plain NBAs"): an update is created when its statement executes (a plain NBA, a zero
// delay), when its delay elapses (`<= #d`) or when its event occurs (`<= @e`), and NBA
// updates are performed in the order they were created. LRM 4.6 b): "NBAs shall be
// performed in the order the statements were executed"; 10.4.2: "if there is clear ordering
// of the execution of a set of nonblocking assignments, then the order of the resulting
// updates of the destination of the nonblocking assignments shall be the same as the
// ordering of the execution"; 15.5.1, of `->>`: it "creates a nonblocking assign update
// event in the time in which the delay control expires or the event control occurs".
// Updates created at one moment (one wheel tick, one occurrence of an event, the leaves of
// one statement) are ordered by the execution of their statements.
//
// A plain `x <= w` executed after the statement `x <= @e v` was armed AND after its event
// occurred is later than the update on every reading, so it is performed after it and wins.
// The update used to commit after every plain NBA of the step, so it won. The groups that
// follow pin the rule where the readings differ (LRM_NOTES note 51, "undecided").
//
// Oracle: the LRM clauses above. iverilog 13 applies an event-controlled update in the
// active region at the occurrence, so every plain NBA of the step wins: it agrees on each
// design here it can run (it has no unpacked structs) and is wrong when a plain NBA runs
// before the occurrence (see "a plain NBA executed before the event commits before the
// update"). Verilator 5.050 orders by source position: it agrees where the arming statement
// is first in the file, and prints the other answer when an earlier `initial` runs
// `-> e; x <= 2;`.
// ---------------------------------------------------------------------------------------
TEST_CASE("a plain NBA executed after the trigger commits after an event-controlled update") {
    SUBCASE("named event, the trigger a step after the arm") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'd1;
                    #1;
                    -> e;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("named event, arm, trigger and plain write in one step") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'd1;
                    -> e;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("a #0 between the trigger and the plain write") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'd1;
                    #1;
                    -> e;
                    #0;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("the edge of a variable written by a blocking assignment") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; logic c = 0;
                initial begin
                    x <= @(posedge c) 8'd1;
                    #1;
                    c = 1;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("a 2-state target") {
        CHECK(run_capture_finish(R"(
            module m;
                bit [3:0] y = 0; event e;
                initial begin
                    y <= @e 4'd1;
                    #1;
                    -> e;
                    y <= 4'd2;
                    #1 $display("y=%0d", y);
                    $finish;
                end
            endmodule)") == "y=2\n");
    }
    SUBCASE("x and z bits") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'b1010_xz01;
                    #1;
                    -> e;
                    x <= 8'bzx01_1100;
                    #1 $display("x=%b", x);
                    $finish;
                end
            endmodule)") == "x=zx011100\n");
    }
    SUBCASE("a real target") {
        CHECK(run_capture_finish(R"(
            module m;
                real r = 0.0; event e;
                initial begin
                    r <= @e 1.5;
                    #1;
                    -> e;
                    r <= 2.5;
                    #1 $display("r=%0.1f", r);
                    $finish;
                end
            endmodule)") == "r=2.5\n");
    }
    SUBCASE("repeat(n): the write follows the occurrence that matured the update") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= repeat (2) @e 8'd1;
                    #1 -> e;
                    #1 -> e;
                    x <= 8'd3;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=3\n");
    }
    SUBCASE("repeat(n), every occurrence in one step") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= repeat (2) @e 8'd1;
                    -> e;
                    -> e;
                    x <= 8'd3;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=3\n");
    }
    SUBCASE("an event list") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e, f;
                initial begin
                    x <= @(e or f) 8'd1;
                    #1;
                    -> f;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("armed by one process, triggered and overwritten by another") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial x <= @e 8'd1;
                initial begin
                    #1;
                    -> e;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("several plain writes after the trigger: the last one wins") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'd1;
                    #1;
                    -> e;
                    x <= 8'd2;
                    x <= 8'd3;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=3\n");
    }
    SUBCASE("the plain write is made by a task or a function") {
        // Subroutine bodies are scanned apart from the processes. iverilog rejects the
        // function form (it has no nonblocking assignment in a function).
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                task automatic wr(input logic [7:0] v);
                    x <= v;
                endtask
                function automatic void fwr(input logic [7:0] v);
                    x <= v;
                endfunction
                initial begin
                    x <= @e 8'd1;
                    #1;
                    -> e;
                    wr(8'd2);
                    #1 $display("task: x=%0d", x);
                    x <= @e 8'd3;
                    #1;
                    -> e;
                    fwr(8'd4);
                    #1 $display("function: x=%0d", x);
                    $finish;
                end
            endmodule)") == "task: x=2\nfunction: x=4\n");
    }
    SUBCASE("a trigger raised in the NBA region, the write in the next iteration") {
        // Not a change: the update commits in the pass its trigger edge commits in, and
        // the plain write is executed by the process that edge wakes, one pass later.
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; logic c = 0;
                initial begin
                    x <= @(posedge c) 8'd1;
                    #1 c <= 1;
                end
                always @(posedge c) x <= 8'd2;
                initial begin #3 $display("x=%0d", x); $finish; end
            endmodule)") == "x=2\n");
    }
}

// The destination shapes the deferred record encodes. A plain write after the trigger
// has to win on exactly the bits it writes and leave the update's other bits alone.
TEST_CASE("a plain NBA after the trigger, per target shape") {
    SUBCASE("unpacked-struct field, one of the two writing a part of it") {
        CHECK(run_capture_finish(R"(
            module m;
                struct { logic [7:0] f; } s, t; event e;
                initial begin
                    s.f = 8'hff; t.f = 8'hff;
                    s.f[3:0] <= @e 4'h5;
                    t.f      <= @e 8'h00;
                    #1;
                    -> e;
                    s.f    <= 8'h00;
                    t.f[0] <= 1'b1;
                    #1 $display("%h %h", s.f, t.f);
                    $finish;
                end
            endmodule)") == "00 01\n");
    }
    SUBCASE("whole write after a part-select update") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 8'hff; event e;
                initial begin
                    x[3:0] <= @e 4'h5;
                    #1;
                    -> e;
                    x <= 8'h00;
                    #1 $display("x=%h", x);
                    $finish;
                end
            endmodule)") == "x=00\n");
    }
    SUBCASE("part-select write over part of the update's bits") {
        // The update writes [3:0]; the later write [5:2]. The bits the update alone owns
        // keep its value, the shared ones take the later write's, the rest are untouched.
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 8'hc0; event e;
                initial begin
                    x[3:0] <= @e 4'hf;
                    #1;
                    -> e;
                    x[5:2] <= 4'h0;
                    #1 $display("x=%h", x);
                    $finish;
                end
            endmodule)") == "x=c3\n");
    }
    SUBCASE("variable-index bit write") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 8'h00; event e; int i = 1;
                initial begin
                    x[3:0] <= @e 4'hf;
                    #1;
                    -> e;
                    x[i] <= 1'b0;
                    #1 $display("x=%h", x);
                    $finish;
                end
            endmodule)") == "x=0d\n");
    }
    SUBCASE("unpacked-array element") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] mem [0:3]; event e;
                initial begin
                    mem[1] = 0; mem[2] = 0;
                    mem[1] <= @e 8'd5;
                    #1;
                    -> e;
                    mem[1] <= 8'd6;
                    mem[2] <= 8'd7;
                    #1 $display("mem=%0d %0d", mem[1], mem[2]);
                    $finish;
                end
            endmodule)") == "mem=6 7\n");
    }
    SUBCASE("unpacked-array element, a variable index") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] mem [0:3]; event e; int i = 2;
                initial begin
                    mem[2] = 0;
                    mem[2] <= @e 8'd5;
                    #1;
                    -> e;
                    mem[i] <= 8'd6;
                    #1 $display("mem=%0d", mem[2]);
                    $finish;
                end
            endmodule)") == "mem=6\n");
    }
    SUBCASE("unpacked-struct field") {
        CHECK(run_capture_finish(R"(
            module m;
                typedef struct { logic [7:0] a; logic [7:0] b; } st_t;
                st_t st; event e;
                initial begin
                    st.a = 0; st.b = 0;
                    st.a <= @e 8'd5;
                    #1;
                    -> e;
                    st.a <= 8'd6;
                    st.b <= 8'd7;
                    #1 $display("st=%0d %0d", st.a, st.b);
                    $finish;
                end
            endmodule)") == "st=6 7\n");
    }
    SUBCASE("a struct field of an array element, a variable index") {
        CHECK(run_capture_finish(R"(
            module m;
                typedef struct { logic [7:0] a; logic [7:0] b; } st_t;
                st_t sa [0:1]; event e; int i = 1;
                initial begin
                    sa[1].a = 0; sa[1].b = 0;
                    sa[1].a <= @e 8'd5;
                    #1;
                    -> e;
                    sa[i].a <= 8'd6;
                    sa[i].b <= 8'd7;
                    #1 $display("sa1=%0d %0d", sa[1].a, sa[1].b);
                    $finish;
                end
            endmodule)") == "sa1=6 7\n");
    }
    SUBCASE("packed-struct field") {
        CHECK(run_capture_finish(R"(
            module m;
                typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pk_t;
                pk_t p = 8'h00; event e;
                initial begin
                    p.lo <= @e 4'h5;
                    #1;
                    -> e;
                    p.lo <= 4'h9;
                    p.hi <= 4'h3;
                    #1 $display("p=%h", p);
                    $finish;
                end
            endmodule)") == "p=39\n");
    }
    SUBCASE("concatenation") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [3:0] a = 0, b = 0; event e;
                initial begin
                    {a, b} <= @e 8'hc5;
                    #1;
                    -> e;
                    {a, b} <= 8'h3a;
                    #1 $display("a=%h b=%h", a, b);
                    $finish;
                end
            endmodule)") == "a=3 b=a\n");
    }
    SUBCASE("a plain write that is out of range does nothing") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] mem [0:3]; event e; int i = 9;
                initial begin
                    mem[1] = 0;
                    mem[1] <= @e 8'd5;
                    #1;
                    -> e;
                    mem[i] <= 8'd6;
                    #1 $display("mem=%0d", mem[1]);
                    $finish;
                end
            endmodule)") == "mem=5\n");
    }
}

// The same reasoning for the delay form, which shares the ready list: `x <= #d v` is
// scheduled as a future event when its statement executes (4.9.4, and the order of the
// updates of Example 6 in 10.4.2), so a plain NBA executed in the instant it fires is
// later than it and wins. The delayed update used to commit after every plain NBA of
// the instant. iverilog 13 agrees.
TEST_CASE("a plain NBA executed when a delayed update fires commits after it") {
    SUBCASE("whole signal") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0;
                initial begin
                    x <= #1 8'd1;
                    #1;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("a longer delay") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0;
                initial begin
                    x <= #2 8'd1;
                    #2;
                    x <= 8'd2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("the plain write is another process's") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0;
                initial x <= #3 8'd1;
                initial begin #3 x <= 8'd2; end
                initial begin #4 $display("x=%0d", x); $finish; end
            endmodule)") == "x=2\n");
    }
    SUBCASE("a part-select update and a narrower plain write") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0;
                initial begin
                    x[3:0] <= #1 4'hf;
                    #1;
                    x[3:2] <= 2'b00;
                    #1 $display("x=%h", x);
                    $finish;
                end
            endmodule)") == "x=03\n");
    }
    SUBCASE("unpacked-array element") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] mem [0:3];
                initial begin
                    mem[1] = 0;
                    mem[1] <= #1 8'd5;
                    #1;
                    mem[1] <= 8'd6;
                    #1 $display("mem=%0d", mem[1]);
                    $finish;
                end
            endmodule)") == "mem=6\n");
    }
    SUBCASE("a plain write executed the step before still loses") {
        // Not a change: it commits at t=1, the delayed update at t=2.
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0;
                initial begin
                    x <= #2 8'd1;
                    #1;
                    x <= 8'd2;
                    #2 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
    }
}

// Two instances of one definition share the emitted code, and each instance's records
// are its own: the plain write of the second, executed when the first has nothing
// waiting, still has to find the second's update. Staggered by the testbench so that a
// check that read the other instance's list would miss it.
TEST_CASE("twin instances order a plain NBA against their own released update") {
    CHECK(run_capture_finish(R"(
        module sub(output logic [7:0] o);
            logic c = 0;
            initial begin o = 0; o <= @(posedge c) 8'd1; end
            task fire; c = 1; o <= 8'd2; endtask
        endmodule
        module m;
            logic [7:0] o0, o1;
            sub s0(o0);
            sub s1(o1);
            initial begin
                #1 s0.fire();
                #1 s1.fire();
                #2 $display("o0=%0d o1=%0d", o0, o1);
                $finish;
            end
        endmodule)") == "o0=2 o1=2\n");
}

// LRM_NOTES note 51, first undecided case: a plain NBA executed AFTER the statement was armed
// but BEFORE its event occurs. 4.6 b) orders NBAs by the execution of their statements,
// which would put the plain write last; 15.5.1 creates the update when the event occurs,
// which puts the update last. Clotho applies 15.5.1 throughout (one rule, independent of
// what else is written), so the update wins. Oracle: none that agrees; iverilog applies the
// update at the occurrence and then the plain NBA, Verilator follows source position (it
// prints 1 when the arming statement is in a later `initial` than the plain write and the
// trigger).
TEST_CASE("a plain NBA executed before the event commits before the update") {
    SUBCASE("the plain write, then the trigger") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'd1;
                    #1;
                    x <= 8'd2;
                    -> e;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
    }
    SUBCASE("the same, with the plain write in the instant of the arm") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'd1;
                    x <= 8'd2;
                    #1 -> e;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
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

// Updates created at one moment are ordered by the execution of their statements. One
// value change of a signal is one moment however many controls it satisfies, so `@(c)` and
// `@(posedge c)` records released by it keep statement order whichever kind comes first,
// rather than the order of the buckets the runtime scans.
TEST_CASE("updates released by one change keep the order of their statements") {
    SUBCASE("the posedge control first") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; logic c = 0;
                initial begin
                    x <= @(posedge c) 8'd1;
                    x <= @(c) 8'd2;
                    #1 c = 1;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("the any-change control first") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; logic c = 0;
                initial begin
                    x <= @(c) 8'd1;
                    x <= @(posedge c) 8'd2;
                    #1 c = 1;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("one occurrence of a named event") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e;
                initial begin
                    x <= @e 8'd1;
                    x <= @(e) 8'd2;
                    x <= @e 8'd3;
                    #1 -> e;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=3\n");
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

// A plain NBA between two releases is later than the first and earlier than the second.
// Guards the order the copy gives (the unresolved readings agree here).
TEST_CASE("a plain NBA between two releases commits between their updates") {
    SUBCASE("the first release, the plain write, the second release") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    #1 -> e1; x <= 8'd3; -> e2;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=2\n");
    }
    SUBCASE("the other way round") {
        CHECK(run_capture_finish(R"(
            module m;
                logic [7:0] x = 0; event e1, e2;
                initial begin
                    x <= @e1 8'd1;
                    x <= @e2 8'd2;
                    #1 -> e2; x <= 8'd3; -> e1;
                    #1 $display("x=%0d", x);
                    $finish;
                end
            endmodule)") == "x=1\n");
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
