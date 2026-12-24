#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

// `program` blocks per LRM §24. A program elaborates exactly like a module --
// same scope, same variables, same subroutines -- and differs in one thing: its
// `initial` procedures run in the Reactive region (§24.3) rather than the
// Active one, so everything they print lands after the Active-region work of
// the same time slot. When the last one completes the simulation ends on its
// own (§24.3, the implicit $finish).
//
// The region is observable only as print ordering, so that is what these check.
//
// Before this existed, `program` was accepted and silently lowered as a plain
// module, which put its initials in the Active region -- a wrong-scheduling bug
// that happened to print plausibly. Every shape not verified here is refused
// loudly rather than given module semantics again.

namespace {

// JIT-run a design and capture stdout (mirrors display_test.cpp / final_test.cpp).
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

// Assert that `source` is rejected by the frontend with a diagnostic containing
// `needle`. Covers both clotho's own guards and the LRM 24.3 rules slang
// enforces before lowering ever sees them.
void check_rejected(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find(needle) != std::string::npos, r.diagnostic_text());
}

// Assert that `source` lowers but the backend refuses it, with `needle` in the
// message it writes to stderr. Used for the two rejections that are properties
// of the emitted schedule rather than of the source.
void check_backend_rejected(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stderr);
    const int saved = dup(fileno(stderr));
    dup2(fileno(tmp), fileno(stderr));

    ir::run_jit(*r.module);

    std::fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);

    std::rewind(tmp);
    std::string err;
    char        buf[256];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        err.append(buf, n);
    }
    std::fclose(tmp);
    CHECK_MESSAGE(err.find(needle) != std::string::npos, err);
}

} // namespace

// -- LRM 24.3: the implicit finish -------------------------------------------

// A design with no program at all must be untouched by any of this: no reactive
// ring, no countdown, and an initial that still runs in the Active region.
TEST_CASE("a design with no program is unaffected") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          always @(posedge clk) $display("MODULE");
          initial begin @(posedge clk); $display("INITIAL"); end
          initial #20 $finish;
        endmodule
    )") == "MODULE\nINITIAL\nMODULE\n");
}

// -- $exit (LRM 24.7) --------------------------------------------------------
//
//   Calling $exit from a thread or its descendent thread originating in an
//   initial procedure of a program block shall terminate all initial procedures
//   and their descendent threads within that originating program block. Calling
//   $exit from a thread or its descendent thread that does not originate in an
//   initial procedure in a program shall be ignored, and a warning may be issued
//   to indicate that the call to $exit has been ignored.
//
// So $exit is the 24.3 termination above, requested early and from the inside:
// it ends the program's OWN `initial` procedures as well as their descendants,
// which is what makes it different from `disable fork`. It is emitted as the
// `process::kill` subtree abort over that instance's `initial`s plus its
// termination root, and it does no counting of its own -- every terminated
// `initial` still passes through the program-end path exactly once, so the
// per-program counter cannot be double-decremented and the design-wide implicit
// $finish still fires exactly once. Each case therefore also pins that the run
// ENDS: a leaked counter would show up as the module's late $display appearing.
//
// The calling thread is itself one of the things being terminated, so every case
// checks that the statement after $exit does not print.

// A module's virtual call into an unrelated hierarchy cannot reach the program's override, so
// it does not make the override's program ambiguous.
TEST_CASE("an unrelated class's virtual call does not share a program's $exit override") {
    CHECK(run_capture(R"(
        module t;
          class U; virtual task stop(); $display("module"); endtask endclass
          initial begin U u; u = new; u.stop(); end
          program p;
            class B; virtual task stop(); endtask endclass
            class D extends B; virtual task stop(); $exit; endtask endclass
            initial begin
              B h; D d;
              d = new; h = d;
              #1 h.stop();
              $display("never after exit");
            end
          endprogram
        endmodule
    )") == "module\n");
}

// Twin instances of one program run one body (cli_test: --stat=unit-code), and each `$exit`
// ends the program it is in: p0 exits at 6 and takes its orphan and its sibling `initial`
// with it, while p1 runs on untouched until it exits at 21.
TEST_CASE("$exit in twin instances of a program ends only its own instance") {
    CHECK(run_capture(R"(
        module t;
          p p0(.d(5));
          p p1(.d(20));
        endmodule

        program p(input int d);
          task automatic bail();
            $display("[%0t] %m bailing", $time);
            $exit;
            $display("never");
          endtask
          initial begin
            #1;
            fork begin #(d * 10) $display("[%0t] %m orphan", $time); end join_none
            #d;
            bail();
            $display("never after call");
          end
          initial begin #100 $display("[%0t] %m sibling", $time); end
        endprogram
    )") == "[6] t.p0.bail bailing\n[21] t.p1.bail bailing\n");
}

// The second sentence: a thread that does not originate in a program `initial`
// gets nothing at all, not an error -- clotho used to refuse $exit outright,
// which is itself non-compliant. The design thread continues on the next
// statement, and the program's own end still stops the run at 40. The ignored
// call also produces a `program-exit-ignored` warning, which is a diagnostic
// rather than output, so it is not visible here.
TEST_CASE("$exit in design code is ignored and the thread continues") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          p pi();
          initial begin
            #10 $exit;
            $display("[%0t] MODULE continues", $time);
          end
          initial begin #200 $display("[%0t] MODULE late", $time); $finish; end
        endmodule

        program p;
          initial #40 $display("[%0t] PROGRAM done", $time);
        endprogram
    )") == "[10] MODULE continues\n[40] PROGRAM done\n");
}

// TODO: $exit in a subroutine whose calling thread is not statically known. 24.7
// answers by the thread, and a body lowered once for every caller cannot name
// one: here `bail` is reached from a program `initial` AND from a module
// `initial`, so the same lowered task would have to be both the "terminate that
// program" arm and the "shall be ignored" arm. Needs per-thread program identity
// in the control block. Refused rather than picking an instance.
TEST_CASE("$exit in a subroutine with no single owning program is rejected") {
    check_backend_rejected(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          task automatic bail(); $exit; endtask
          p pi();
          initial begin @(posedge clk); bail(); end
          initial #100 $finish;
        endmodule

        program p;
          initial begin @(posedge t.clk); t.bail(); end
        endprogram
    )",
                           "reachable from more than one program instance");
}

// TODO: $exit inside a function. A function is not a coroutine and has no abort
// exit, and the abort poll that would carry the termination out to its caller is
// emitted only after a suspending op -- a plain call is not one -- so the caller
// would run on past the point 24.7 ends its thread. The shape that would carry
// it is the may-finish closure $finish already uses.
TEST_CASE("$exit inside a function is rejected") {
    check_backend_rejected(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          p pi();
          initial #100 $finish;
        endmodule

        program p;
          function int bail(); $exit; return 1; endfunction
          initial begin @(posedge t.clk); if (bail() == 1) $display("no"); end
        endprogram
    )",
                           "`$exit` inside a function is not supported");
}

// $exit before a sibling `initial` has ever run. Both are seeded onto the reactive
// ring at time zero, and the first to be resumed exits before the second has
// started, so the second is marked while it is still queued at its initial
// suspend -- it has no activation for the mark walk to force-wake. Nothing else in
// the design can produce that state: only $exit names a procedure by its static
// control block. Without the entry test in lower_group the terminated procedure
// would run its whole head segment and print, which is what this pins.
TEST_CASE("$exit terminates a sibling initial that has not started yet") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          p pi();
          initial begin #100 $display("[%0t] MODULE late", $time); $finish; end
        endmodule

        program p;
          initial begin
            $display("[%0t] first runs", $time);
            $exit;
          end
          initial $display("[%0t] second must not run", $time);
        endprogram
    )") == "[0] first runs\n");
}

// -- Program input ports read settled ----------------------------------------
//
// A value port's copy is a Reactive-region continuous process (24.3.1: "The
// continuous assignment assign tclk = clk; would also be scheduled in the
// Reactive region"), and so is a program's own `assign`. Program code runs in
// Reactive as well, and 4.7 leaves the order of events within one region open,
// so which goes first is Clotho's choice: every queued reactive continuous
// process runs before any program procedural code, so the program always reads
// its inputs settled (docs/design/program-blocks.md, docs/LRM_NOTES.md note
// 50). Before that, both kinds shared one FIFO ring, the seed order put a
// program's `initial` ahead of its port copies, and a copy woken by a design
// write queued behind a program thread already resumed in the same slot.
//
// Oracles, measured: Verilator 5.050 prints the expected output of every case
// here. iverilog 13 agrees except in the two cases where the program thread
// resumes in the slot of the design write, where it prints the stale value: it
// does not schedule program code in the Reactive region at all (see the oracle
// note in program-blocks.md), so the write and the read race there.

// The reported shape: an `initial` reading an input port at time zero must see
// the design's declaration-initialized 1, not the port's power-on x.
TEST_CASE("a program initial reads an input port settled at time zero") {
    CHECK(run_capture(R"(
        module top;
          logic a = 1;
          prog p(a);
          initial #40 $finish;
        endmodule

        program prog(input logic a);
          initial $display("t0 a=%b", a);
        endprogram
    )") == "t0 a=1\n");
}

// The design writes the port's source in slot 5's Active region, which wakes
// the copy; the program's `#5` resumes in the same slot's Reactive region
// (24.3.1: "The standard # delay operator within program blocks schedules
// process resumption in the Reactive region"), already queued when the copy
// wakes. The copy still runs first.
TEST_CASE("a program thread resuming in the slot of a design write reads the port settled") {
    CHECK(run_capture(R"(
        module top;
          logic a = 1;
          initial #5 a = 0;
          prog p(a);
          initial #40 $finish;
        endmodule

        program prog(input logic a);
          initial #5 $display("[%0t] a=%b", $time, a);
        endprogram
    )") == "[5] a=0\n");
}

// A program waiting on its own input port. The port settles before the
// `initial` reaches its `@(a)`, so the wait sees no time-zero x -> 1 -- that
// would be the port catching up with a value the design had all along -- and
// wakes on the design's change at 5.
TEST_CASE("a program waiter on an input port wakes on the design change, not the settle") {
    CHECK(run_capture(R"(
        module top;
          logic a = 1;
          initial #5 a = 0;
          prog p(a);
          initial #40 $finish;
        endmodule

        program prog(input logic a);
          initial begin
            @(a);
            $display("[%0t] a=%b", $time, a);
          end
        endprogram
    )") == "[5] a=0\n");
}

// A program's own `assign` chained behind the port copy: both are reactive
// continuous processes, so the chain settles before the `initial` reads, at
// time zero and again in slot 5 after the design write.
TEST_CASE("a program initial reads its own assign of an input port settled") {
    CHECK(run_capture(R"(
        module top;
          logic a = 1;
          initial #5 a = 0;
          prog p(a);
          initial #40 $finish;
        endmodule

        program prog(input logic a);
          logic t;
          assign t = a;
          initial begin
            $display("[%0t] t=%b", $time, t);
            #5 $display("[%0t] t=%b", $time, t);
          end
        endprogram
    )") == "[0] t=1\n[5] t=0\n");
}

// The drain order holds for the whole Reactive region, not only at its start. One
// program thread triggers an event, which queues another program's reading
// thread, and then writes the variable that port copies: the copy is queued
// BEHIND the reader, and still runs before it. The reader being queued first is
// what the event buys, independent of which timer the wheel fires first.
TEST_CASE("a port copy woken behind a queued program thread still settles before it reads") {
    CHECK(run_capture(R"(
        module top;
          logic d = 0;
          event go;
          prog1 p1();
          prog2 p2(d);
          initial #40 $finish;
        endmodule

        program prog1;
          initial begin
            #5;
            -> top.go;
            top.d = 1;
          end
        endprogram

        program prog2(input logic a);
          initial begin
            @(top.go);
            $display("[%0t] a=%b", $time, a);
          end
        endprogram
    )") == "[5] a=1\n");
}

// The canonical testbench shape, and the one docs/design/clocking-blocks.md said
// was blocked on this work: a clocking block inside a program sampling an `input`
// port. The clockvar is ordinary Clause 14 machinery reading an ordinary
// program-scope signal; the port contributes nothing of its own to it.
//
// The clocking EVENT is a design signal by hierarchical reference rather than a
// second input port, which is what LRM 24.4 asks for -- "Programs that read
// design values exclusively through clocking blocks with clocks that are design
// signals are insensitive to read-write races" -- and a program port is not a
// design signal (24.3: "Variables declared within the scope of a program,
// including variables declared as ports, are called program variables"). A
// port-clocked block also exposes a scheduler gap that predates and outlives this
// phase: sampling runs in Observed, which precedes Reactive, so a clock only
// updated by the reactive-home port copy is not seen until a later pass through
// Observed. Recorded in docs/design/program-blocks.md.
//
// `d` is driven a full step before each edge, so the sample is the same value
// whether the block reads the pre-edge shadow (the #1step default) or the live
// signal, and the observable is only that the port's value reached the clockvar.
TEST_CASE("a clocking block in a program samples an input port") {
    CHECK(run_capture(R"(
        module t;
          bit       clk = 0;
          bit [7:0] d   = 0;
          always #5 clk = ~clk;
          initial begin #2 d = 8'd6; #10 d = 8'd7; end
          p pi(d);
          initial #40 $finish;
        endmodule

        program p(input bit [7:0] d);
          clocking cb @(posedge t.clk); input d; endclocking
          initial begin
            repeat (2) begin
              @(cb);
              $display("[%0t] PROGRAM cb.d=%0d", $time, cb.d);
            end
          end
        endprogram
    )") == "[5] PROGRAM cb.d=6\n[15] PROGRAM cb.d=7\n");
}

// Both multiply-driven port shapes are now implemented, not refused: see the
// "Reactive net resolution" banner at the end of this file.

// A container port reaches the pre-existing refusal through a program exactly as
// through a module -- the copy would have to deep-copy a handle on every change
// of the source and detect that change through a heap buffer. Nothing about it is
// program-specific, so the message names no construct.
TEST_CASE("a container program port is rejected") {
    check_rejected(R"(
        module t;
          int fifo[$];
          p pi(fifo);
          initial #10 $finish;
        endmodule
        program p(input int fifo[$]); initial $display("no"); endprogram
    )",
                   "a dynamic-array, queue or associative-array port connection is not supported");
}

// build_inout_aliases needs a single canonical net to collapse onto and a
// bit-select has none. Refused identically for a module (xhier_test.cpp), so this
// message needs no program wording either.
TEST_CASE("a non-whole-signal inout program port connection is rejected") {
    check_rejected(R"(
        module t;
          wire [1:0] w;
          p pi(w[0]);
          initial #10 $finish;
        endmodule
        program p(inout wire b); initial $display("no"); endprogram
    )",
                   "inout/ref port with a non-whole-signal connection is not supported");
}

// -- The home region belongs to the thread (LRM 24.3.1, 24.5) ----------------
//
// 24.3.1:
//
//   Once a program process starts a thread of execution, all subsequent blocking
//   statements in that thread are scheduled in the Reactive region. This includes
//   subroutine code called by the thread, even if the subroutine code is declared
//   in a module, package, or interface. Effectively, a section of sequential code
//   anywhere in the design or testbench inherits the scheduling region of the
//   thread that calls it.
//
// 24.5 says the same thing about the shape it is easiest to hit: "When a task
// within a design module is called from a program, it shall use the reactive
// region set for its scheduling activities."
//
// So the region is NOT a property of the body. A body only program code reaches
// folds Reactive, a body only ordinary code reaches folds Active, and a body BOTH
// reach carries its caller's answer in its coroutine frame
// (build_shared_home_fns / home_ptr in ir/llvm/Scheduler.cpp). Every case below is an
// ordering observable, since that is the only way the region shows.

// 24.5's own example, as close to the clause's text as clotho's tests get:
//
//   module ...
//     task T;
//      S1: a = b;     // executes in reactive region set if called from a program
//      #5;
//      S2: b <= 1'b1; // executes in reactive region set if called from a program
//     endtask
//   endmodule
//
// The task is declared in the module and called hierarchically from the program,
// which is legal by 24.5's own first paragraph ("Programs are allowed to call
// subroutines in other programs or within design modules"). Its `#10` matures on
// the clock posedge at 15, where the module also has Active-region work, so the
// print order is the region: MODULE first, the task's resume second.
//
// The task is reached from program code ONLY here, so its home is folded Reactive
// at lowering time -- no ramp parameter, no load. The next case is the shared one.
TEST_CASE("a design module's suspending task called from a program uses Reactive") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          always @(posedge clk) $display("[%0t] MODULE active", $time);
          task automatic T(); #10; $display("[%0t] TASK resumed", $time); endtask
          p pi();
          initial #40 $finish;
        endmodule

        program p;
          initial begin
            @(posedge t.clk);
            t.T();
            $display("[%0t] P after task", $time);
          end
        endprogram
    )") == "[5] MODULE active\n"
           "[15] MODULE active\n[15] TASK resumed\n[15] P after task\n");
}

// A concurrent assertion's action block beside a shared task, in one design. The
// action block is reactive code with a home of its own, and it is stated at the
// PEND site rather than inherited: LRM 4.4.2.5 hands the block to the Reactive
// region of the slot whatever region decided the verdict, so lower_reactive_pend
// ramps it with a Reactive home even though the Observed process that pends it is
// active-home.
//
// This is the case the retired `reject_shared_reactive_suspend` was written for,
// approached from the reachable side. A suspending task cannot be called from an
// action block at all -- the frontend refuses it because it cannot trace the body
// (see tests/sva_test.cpp, "a task call in an assertion action block"), which is
// why that backend refusal was never reachable in practice. What IS reachable,
// and what this pins, is the two mechanisms coexisting: the shared task's ramp
// parameter is present design-wide, and the action block's ramp gets the constant
// Reactive rather than a load of the pending thread's home.
//
// Two slots, each pinning one half. In slot 5 the assertion fails (its Preponed
// sample of `v` is still 1, since the module only clears it at 6), so the action
// block runs in that slot's Reactive -- after the module initial's Active print.
// In slot 15 the two `bump` activations mature together, and the wheel delivers
// them into different rings, so the active one drains first. The clock's own
// toggler is deliberately not printed from: it is a wheel entry too, and its
// order against a `bump` timer inside one bucket is not a region fact.
//
// Simulation ends at 15, when the program's only initial completes, so the
// assertion never reaches the posedge at 25.
TEST_CASE("an assertion action block and a shared suspending task coexist") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          int v = 1;
          always #5 clk = ~clk;
          ap: assert property (@(posedge clk) v == 0)
              else $display("[%0t] ACTION block", $time);
          task automatic bump(input int id);
            #10;
            $display("[%0t] bump resumed id=%0d", $time, id);
          endtask
          p pi();
          initial #6 v = 0;
          initial begin #5 $display("[%0t] MODULE initial", $time); bump(1); end
          initial #100 $finish;
        endmodule

        program p;
          initial begin #5; t.bump(2); end
        endprogram
    )") == "[5] MODULE initial\n"
           "[5] ACTION block\n"
           "[15] bump resumed id=1\n"
           "[15] bump resumed id=2\n");
}

// The other side of the classification, and the regression this most needs: a
// task NO program reaches keeps folding the Active home. `modonly` is called only
// from the module `initial`, so nothing about it changes -- and because no body in
// this design is shared, the ramp parameter is not emitted at all, which is the
// "identical signatures for a design with no shared body" property.
//
// Slot 15 holds both the module task's #10 and the program initial's #15, so the
// active ring draining before the reactive one is the observable.
TEST_CASE("a task called only from module code still suspends into Active") {
    CHECK(run_capture(R"(
        module t;
          int v = 0;
          always @(v) $display("[%0t] MODULE cascade v=%0d", $time, v);
          task automatic modonly(); #10; $display("[%0t] MOD task resumed", $time); endtask
          p pi();
          initial begin #5; modonly(); v = 1; end
          initial #100 $finish;
        endmodule

        program p;
          initial begin
            #15 $display("[%0t] PROGRAM reactive", $time);
            #10 $display("[%0t] PROGRAM done", $time);
          end
        endprogram
    )") == "[15] MOD task resumed\n"
           "[15] MODULE cascade v=1\n"
           "[15] PROGRAM reactive\n"
           "[25] PROGRAM done\n");
}

// -- A clocking event on a program signal (LRM 24.3.1) -----------------------
//
// LRM 24.3 fixes the population by declaring scope:
//
//   Variables declared within the scope of a program, including variables
//   declared as ports, are called program variables. [...] Program variables
//   and nets are collectively termed program signals.
//
// and 24.3.1 says what clocking an Observed-region body off one would require:
//
//   If an assertion is clocked by activity on a program object (not
//   recommended), the scheduler will iterate from the reactive region set back
//   around the outer loop in Figure 4-1, through the Observed region, where the
//   assertion is evaluated.
//
// Clotho's loop does not close that way -- `reactive.done` re-settles to the
// active drain or falls through to Postponed, never back to `wheel.check` -- so
// a clock written only in the reactive region set is not seen until the NEXT
// slot's Observed pass. That was a SILENT one-slot-late answer, and it is now
// two loud refusals. Both fixes and the termination argument a real one needs
// are recorded on `program_clock_signal` and in
// docs/design/program-blocks.md.
//
// The cases below deliberately do not need a clock reader anywhere in the
// Active region: any Active reader's wake leaves the active ring non-empty at
// `reactive.done`, control returns to the active drain, and Observed is then
// re-entered by accident -- which is why this never surfaced.

// A program PORT is a program signal, not a design signal, however the design
// drives the other side of it. This is the shape closest to LRM 24.3's own
// `program test (input clk, ...)` example, which is why it is first: the port
// copy is a reactive-home continuous process (24.3.1's `assign tclk = clk;`
// sentence), so `pclk` changes in Reactive, one region after the Observed pass
// that would have to sample it.
TEST_CASE("a clocking block in a program clocked by a program port is rejected") {
    check_rejected(R"(
        module t;
          bit         clk = 0;
          logic [7:0] d   = 0;
          always #5 clk = ~clk;
          p pi(clk, d);
          initial #40 $finish;
        endmodule

        program p(input bit pclk, input logic [7:0] pd);
          clocking cb @(posedge pclk); input pd; endclocking
          initial begin @(cb); $display("unreachable"); end
        endprogram
    )",
                   "a clocking block clocked by the program signal");
}

// The same defect without any port: a program-local variable the program's own
// Reactive code writes. This is the route that pre-dates the port work, and the
// needle here pins the REGION half of the message the case above pins the
// construct half of.
TEST_CASE("a clocking block in a program clocked by a program variable is rejected") {
    check_rejected(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          p pi();
          initial #40 $finish;
        endmodule

        program p;
          bit tclk = 0;
          int v    = 0;
          clocking cb @(posedge tclk); input v; endclocking
          initial begin
            @(posedge t.clk) tclk = 1;
            @(cb) $display("unreachable");
          end
        endprogram
    )",
                   "the block samples in the Observed region");
}

// The assertion half, and the shape 24.3.1's sentence is literally about. A
// monitor is an Observed body too, so it is the same one-slot-late answer -- and
// the refusal is separate because the fix is not: a monitor detects its clock
// edge from the Preponed shadow, which does not change within a step, so it
// cannot survive a second Observed pass of the same slot the way a clocking
// block can.
TEST_CASE("an assertion in a program clocked by a program port is rejected") {
    check_rejected(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          p pi(clk);
          initial #40 $finish;
        endmodule

        program p(input bit pclk);
          int v = 0;
          ap: assert property (@(posedge pclk) v == 0);
          initial begin @(posedge t.clk); #20; end
        endprogram
    )",
                   "a concurrent assertion clocked by the program signal");
}

// And the assertion on a program-local clock, needling the region half.
TEST_CASE("an assertion in a program clocked by a program variable is rejected") {
    check_rejected(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          p pi();
          initial #40 $finish;
        endmodule

        program p;
          bit tclk = 0;
          int v    = 0;
          ap: assert property (@(posedge tclk) v == 0);
          initial begin @(posedge t.clk) tclk = 1; #20; end
        endprogram
    )",
                   "the assertion is evaluated in the Observed region");
}

// `default clocking` inside a program, and `##n` against it, on a design clock.
// Both go through the same clocking_event / clocking_state path the refusal now
// sits in, so this is the case that catches an over-refusal there; nothing else
// in the suite pins a `default clocking` declared in a program scope.
//
// The block carries no clocking item, which LRM 14.3's `{ clocking_item }` admits
// and which is all `##n` needs -- it waits on the block's event (LRM 14.11), not
// on a clockvar. Written as the inline `default clocking` declaration rather than
// a `clocking` block plus a separate `default clocking cb;`, because the standalone
// form is a member kind clotho's module-member walk has no case for and would
// refuse -- an unrelated gap, and not one this case is here to measure.
//
// Derived instants, and they are not derived blind: this is
// `tests/clocking_test.cpp`'s "a cycle delay waits for that many clocking events"
// moved from a module into a program, with the same clock and the same two delays.
// Clocking events at each `t.clk` posedge: 5, 15, 25. `##1` from time 0 resumes at
// the first, 5. `##2` from there resumes at the third, 25 -- the event already
// consumed at 5 does not count toward it. 25 is also where the only initial ends,
// so LRM 24.3's implicit $finish fires there and the module's #100 is never
// reached. Only the instants are observable here, not the region, since nothing
// else prints in either slot.
TEST_CASE("a default clocking in a program drives ##n from a design clock") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          always #5 clk = ~clk;
          p pi();
          initial #100 $finish;
        endmodule

        program p;
          default clocking cb @(posedge t.clk); endclocking
          initial begin
            ##1 $display("[%0t] after one cycle", $time);
            ##2 $display("[%0t] after two more", $time);
          end
        endprogram
    )") == "[5] after one cycle\n"
           "[25] after two more\n");
}

// -- Reactive net resolution (LRM 24.3.2, 6.6) -------------------------------
//
// 24.3.2:
//
//   Similarly, the driving and resolution of nets on the other side of a program
//   port connection also occurs in the reactive region set. Such driving and
//   resolution occurs immediately after an event causes a change to a driver on a
//   program net. Design processes sensitive to those cross-region variables and
//   nets are scheduled for wake up in the active region set.
//
// A multiply-driven net is folded from its per-driver slots by ONE resolver
// process (emit_wire_resolvers), so it has exactly one resolution region. When
// any driver of the net is program-side, that resolver is reactive-home -- which
// necessarily moves the net's DESIGN-side drivers' resolution into Reactive too.
// The clause does not distinguish which driver changed, and per-driver resolution
// regions (two resolvers folding one net) are not a thing any sentence of the LRM
// asks for. docs/design/program-blocks.md A5 records the decision.
//
// The observable is print order, as everywhere else in this file: a design reader
// of a reactively-resolved net cannot run until the next Active iteration, so a
// program's reactive print beats it. The last case is the control that pins the
// opposite order for a net with no program driver, and it is what makes the rest
// mean anything.

// A design net driven by BOTH a program output port and a design continuous
// assign. The program drives z, so LRM 6.6's Table 6-2 gives the design driver's
// value ("z" row: z vs 1 -> 1) and `w` simply follows `r` -- the fold is not what
// this case measures, the REGION of the fold is.
//
// At t=5 the active region set does `clk` -> `r = 1` -> the design driver's slot
// store. The resolver does not run there: it is reactive-home because `pi`'s
// output port is one of the net's drivers. So `w` changes in Reactive, alongside
// the program's own print, and `always @(posedge w)` -- a DESIGN process -- is
// woken into the Active region of the NEXT iteration of the scheduling loop,
// which is 24.3.2's last sentence exactly.
TEST_CASE("a program output port makes a resolved design net resolve in Reactive") {
    CHECK(run_capture(R"(
        module t;
          bit   clk = 0;
          logic r = 0;
          wire  w;
          always #5 clk = ~clk;
          always @(posedge clk) r = 1;
          assign w = r;
          p pi(w);
          always @(posedge w) $display("[%0t] DESIGN w=%b", $time, w);
          initial #40 $finish;
        endmodule

        program p(output o);
          assign o = 1'bz;
          initial begin @(posedge t.clk); $display("[%0t] PROGRAM mark", $time); #20; end
        endprogram
    )") == "[5] PROGRAM mark\n[5] DESIGN w=1\n");
}

// The same net read by the program's OWN reactive code, which is the half of
// 24.3.2 a design-side reader cannot see: the program waits on the resolved net
// `t.w` and must observe the new value in the reactive region set of slot 5, not
// a region or a slot later. Had the resolver stayed Active-home, the fold would
// land in the next Active iteration and this wait would resume in the Reactive
// region AFTER it -- i.e. the design reader would print first, which is the
// staleness the refusal this replaced was protecting against.
//
// `#20` after the print, so the implicit $finish (24.3) cannot end the run before
// the design reader gets its next Active iteration.
TEST_CASE("a program reads its own reactively-resolved net without a region of lag") {
    CHECK(run_capture(R"(
        module t;
          bit   clk = 0;
          logic r = 0;
          wire  w;
          always #5 clk = ~clk;
          always @(posedge clk) r = 1;
          assign w = r;
          p pi(w);
          always @(posedge w) $display("[%0t] DESIGN w=%b", $time, w);
          initial #40 $finish;
        endmodule

        program p(output o);
          assign o = 1'bz;
          initial begin @(posedge t.w); $display("[%0t] PROGRAM w=%b", $time, t.w); #20; end
        endprogram
    )") == "[5] PROGRAM w=1\n[5] DESIGN w=1\n");
}

// The same thing reached without any port at all: a program's hierarchical
// `assign` to a design net that the design also drives. This is the shape phase
// A2 refused, and it is the reason A5 is not a port question -- 24.3.1 puts "the
// continuous assignment assign tclk = clk;" in the Reactive region whether or not
// a port is involved.
TEST_CASE("a program's hierarchical assign to a multiply-driven net resolves in Reactive") {
    CHECK(run_capture(R"(
        module t;
          bit   clk = 0;
          logic r = 0;
          wire  w;
          always #5 clk = ~clk;
          always @(posedge clk) r = 1;
          assign w = r;
          always @(posedge w) $display("[%0t] DESIGN w=%b", $time, w);
          p pi();
          initial #40 $finish;
        endmodule

        program p;
          assign t.w = 1'bz;
          initial begin @(posedge t.clk); $display("[%0t] PROGRAM mark", $time); #20; end
        endprogram
    )") == "[5] PROGRAM mark\n[5] DESIGN w=1\n");
}

// The mirror on the program side of the boundary: a program INPUT port whose net
// has a second driver. The second driver can only come from another program --
// LRM 24.3 makes a design reference to a program signal an error but explicitly
// allows "hierarchical references to extend from one program scope to another
// program scope" -- so `q` is what makes `pi.pw` multiply-driven. Both of its
// drivers are program-side (the input copy, and `q`'s assign), so nothing about
// the design's schedule moves here.
//
// The whole chain after the design's Active print is reactive: the input copy
// stores its slot, the resolver folds `pw`, and `p`'s wait resumes on it -- all
// before the slot's next active region set. `q` has no `initial`, so it
// contributes nothing to the implicit $finish (24.3, "if there is at least one
// initial procedure"); `p`'s ends at 25 and ends the run.
TEST_CASE("a program input port net with a second program driver resolves in Reactive") {
    CHECK(run_capture(R"(
        module t;
          bit  clk = 0;
          wire d;
          always #5 clk = ~clk;
          assign d = clk;
          always @(posedge d) $display("[%0t] DESIGN d=%b", $time, d);
          p pi(d);
          q qi();
          initial #40 $finish;
        endmodule

        program p(input pw);
          initial begin @(posedge pw); $display("[%0t] PROGRAM pw=%b", $time, pw); #20; end
        endprogram

        program q;
          assign t.pi.pw = 1'bz;
        endprogram
    )") == "[5] DESIGN d=1\n[5] PROGRAM pw=1\n"
           // `p`'s initial ends on the `#20`, so the run lives to 25 and the
           // design print repeats at 15 and 25. The observable under test is the
           // slot-5 pair: the design's Active print, then the program's read of a
           // net folded by a reactive-home resolver.
           "[15] DESIGN d=1\n[25] DESIGN d=1\n");
}
