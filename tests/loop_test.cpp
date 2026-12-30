#include <doctest/doctest.h>

#include <format>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Refusal.h"
#include "Subprocess.h"
#include "ir/Module.h"

using namespace clotho;
using test::run_capture;

namespace {

// JIT-run a design that ends via $finish and return its stdout. The simulation
// gets a process of its own (Subprocess.h explains why $finish cannot share
// the runner's); lowering here as well is what reports a broken source.
// Use this, not run_capture, for any free-running process — e.g. a
// clock-generating `always` — that only stops at $finish.
std::string run_capture_finish(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return test::run_design_subprocess(source);
}

// Does the IR of any process contain at least one instruction with the tag?
bool any_process_has_tag(const ir::Module& m, ir::Inst::Tag tag) {
    for (const ir::Process& p : m.processes()) {
        for (size_t i = 0; i < p.ir.inst_count(); ++i) {
            if (p.ir.tag(static_cast<ir::Index>(i)) == tag) {
                return true;
            }
        }
    }

    return false;
}

// How many times `needle` occurs in `text`: the reports a run wrote to stderr.
size_t occurrences(const std::string& text, std::string_view needle) {
    size_t n = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) {
        ++n;
    }

    return n;
}

} // namespace

TEST_CASE("for loop lowers to a Loop instruction") {
    const LowerResult r = lower_text(R"(
        module m;
            initial for (int i = 0; i < 3; i = i + 1) $display("%0d", i);
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Loop));
}

// 12.7.1, 13.4.1: a function's value, called in the step, is discarded, with a warning.
TEST_CASE("for loop step that calls a nonvoid function") {
    CHECK(run_capture(R"(
        module m;
            int i, steps;
            function int adv(); steps++; return steps; endfunction
            initial begin
                for (i = 0; i < 2; i++, adv()) ;
                $display("%0d %0d", i, steps);
            end
        endmodule
    )") == "2 2\n");
}

// forever lowers to a Loop (a constant-true condition). Not executed: with no
// $finish / break support it would never drain the wheel.
TEST_CASE("forever loop lowers to a Loop instruction") {
    const LowerResult r = lower_text(R"(
        module m;
            integer n;
            initial forever begin n = n + 1; #1; end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Loop));
}

// Lowers to the generic Loop instruction.
TEST_CASE("repeat loop lowers to a Loop") {
    const LowerResult r = lower_text(R"(
        module m;
            initial repeat (3) $display("x");
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Loop));
}

// A sensitivity-less `always` is an implicit forever loop around its body (LRM
// 9.2.2): `always #5 clk = ~clk;` is a free-running clock. Each toggle drives a
// posedge-sensitive process that counts edges and stops the run.
TEST_CASE("always with a delay is a free-running clock") {
    CHECK(run_capture_finish(R"(
        module m;
            reg clk;
            integer count;
            initial begin clk = 0; count = 0; end
            always #5 clk = ~clk;
            always @(posedge clk) begin
                count = count + 1;
                $display("posedge %0d", count);
                if (count == 3) $finish;
            end
        endmodule
    )") == "posedge 1\nposedge 2\nposedge 3\n");
}

// The implicit forever loop re-enters the body, so a multi-statement block with
// several internal delays cycles indefinitely until $finish.
TEST_CASE("always block with multiple internal delays cycles") {
    CHECK(run_capture_finish(R"(
        module m;
            reg a;
            integer n;
            initial begin a = 0; n = 0; end
            always begin
                #1 a = 1;
                #1 a = 0;
                n = n + 1;
                $display("cycle %0d", n);
                if (n == 3) $finish;
            end
        endmodule
    )") == "cycle 1\ncycle 2\ncycle 3\n");
}

// A sensitivity-less `always` lowers to an implicit forever Loop, not a
// run-once body.
TEST_CASE("sensitivity-less always lowers to a Loop") {
    const LowerResult r = lower_text(R"(
        module m;
            reg clk;
            always #5 clk = ~clk;
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Loop));
}

// -- do-while / break / continue (12.7). Oracle: iverilog. --

TEST_CASE("do-while lowers to a Loop instruction") {
    const LowerResult r = lower_text(R"(
        module m;
            integer i;
            initial begin i = 0; do i = i + 1; while (i < 3); end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Loop));
}

// -- disable of a named block (LRM 9.6.2). A `disable` naming a block that
// lexically encloses it is a structured multi-level exit — the only one the
// language has, since SV has no labelled break — so it belongs beside
// break/continue. --

// The lexical form is the only one lowered, and it is lowered as structure: a
// labelled region plus a terminator, no flag and no runtime call.
TEST_CASE("a lexical disable lowers to a named_block region and a disable") {
    const LowerResult r = lower_text(R"(
        module m;
            integer x;
            initial begin : b
                x = 1;
                disable b;
            end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::NamedBlock));
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Disable));
}

// A task call that consumes no time runs to completion inside the call, so the
// process is never parked behind it and there is nothing to double-wake. Refusing
// every task call was over-broad; only a time-consuming one is a park.
TEST_CASE("a target that calls a zero-time task is still a legal remote target") {
    CHECK(run_capture(R"(
        module m;
            task quiet(input integer v);
                $display("helper %0d at %0t", v, $time);
            endtask
            initial begin
                begin : blk
                    quiet(1);
                    #100 $display("never");
                end
                $display("after blk at %0t", $time);
            end
            initial #5 disable blk;
        endmodule
    )") == "helper 1 at 0\nafter blk at 5\n");
}

// A remote `disable` refuses a block whose body calls a task that can park, because the park is
// behind that task's activation and the abort cannot claim it. The predicate knew a timing
// statement and a task call, and let every other way a task parks through: the block then ended
// when the task did, long after the disable (`after B 5` for a disable at 1). Each of these is
// refused now: a blocking assignment's own timing control, a `wait_order`, a built-in blocking
// method (mailbox get, semaphore get) and a virtual task that delays. The same parks written
// in the block itself work and end it at once (oracle: iverilog 13 for the assignment forms).
TEST_CASE("a remote disable refuses a block whose called task parks in any form") {
    const auto refused = [](std::string_view decls) {
        const LowerResult r = lower_text(std::string("module t;\n  event e, f;\n") + std::string(decls) +
                                         R"(
          initial begin : P
            begin : B
              T();
              $display("B end");
            end
          end
          initial #1 disable t.P.B;
        endmodule)");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("can park on a time-consuming task call") != std::string::npos);
    };
    refused("logic y; task T; y = #5 1'b1; endtask");
    refused("logic y; task T; y = @(e) 1'b1; endtask");
    refused("logic y; task T; y = repeat (2) @(e) 1'b1; endtask");
    refused("task T; wait_order (e, f) $display(\"ok\"); else $display(\"bad\"); endtask");
    refused("mailbox #(int) mb = new(); task T; int v; mb.get(v); endtask");
    refused("semaphore sm = new(0); task T; sm.get(); endtask");
    refused("class A; virtual task v(); endtask endclass class D extends A; virtual task v(); #5; endtask endclass\n"
            "  D dd = new; A h = dd; task T; h.v(); endtask");

    // The same parks in the block itself, not behind a task, are woken by the disable.
    CHECK(run_capture(R"(
        module t;
          mailbox #(int) mb = new();
          logic y = 0;
          initial begin : P
            begin : B
              int v;
              mb.get(v);
              $display("never");
            end
            $display("after B %0t", $time);
            begin : C
              y = #5 1;
              $display("never");
            end
            $display("after C %0t y=%b", $time, y);
          end
          initial #1 disable t.P.B;
          initial #3 disable t.P.C;
        endmodule
    )") == "after B 1\nafter C 3 y=0\n");
}

// The park walk (`subroutine_parks`) must give a task the same answer whatever order the call graph
// is entered in. It used to memoize a callee's "no" while its caller was still being read, so in a
// recursive cycle the member reached SECOND was reported clean whenever the park sat behind the call
// back into the cycle: the block that called it was a legal remote target, and the disable took
// effect when the task chain returned (`after B2 5`; iverilog 13 gives `after B2 1`). The park here
// is in X after its call to Y, and B1 (never disabled, but every named block's body is read) enters
// the cycle at X before B2 enters it at Y. Entered the other way round it was already right, so both
// orders are checked, and a cycle of three, where two members were wrongly clean.
TEST_CASE("a remote disable's park walk gives a recursive cycle the same answer from every entry point") {
    const auto refused = [](std::string_view src) {
        const LowerResult r = lower_text(src);
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("can park on a time-consuming task call") != std::string::npos);
    };

    SUBCASE("the member with the park is entered first") {
        refused(R"(
            module t;
              task Y(int n); if (n > 0) X(n - 1); endtask
              task X(int n); Y(n); #5; endtask
              initial begin : P1 begin : B1 X(1); end end
              initial begin : P2 begin : B2 Y(1); end $display("after B2 %0t", $time); end
              initial #1 disable t.P2.B2;
            endmodule
        )");
    }

    SUBCASE("the other member is entered first") {
        refused(R"(
            module t;
              task Y(int n); if (n > 0) X(n - 1); endtask
              task X(int n); Y(n); #5; endtask
              initial begin : P2 begin : B2 Y(1); end $display("after B2 %0t", $time); end
              initial begin : P1 begin : B1 X(1); end end
              initial #1 disable t.P2.B2;
            endmodule
        )");
    }

    SUBCASE("a cycle of three") {
        for (const char* target : { "t.P2.B2", "t.P3.B3" }) {
            refused(std::string(R"(
                module t;
                  task Z(int n); if (n > 0) X(n - 1); endtask
                  task Y(int n); Z(n); endtask
                  task X(int n); Y(n); #5; endtask
                  initial begin : P1 begin : B1 X(1); end end
                  initial begin : P2 begin : B2 Y(1); end end
                  initial begin : P3 begin : B3 Z(1); end end
                  initial #1 disable )") +
                    target + R"(;
                endmodule
            )");
        }
    }

    // A cycle that parks nowhere is not refused, and the disable ends the block at once.
    SUBCASE("a cycle with no park is still a legal target") {
        CHECK(run_capture(R"(
            module t;
              task Y(int n); if (n > 0) X(n - 1); endtask
              task X(int n); Y(n); endtask
              initial begin : P
                begin : B X(2); #10 $display("never"); end
                $display("after B %0t", $time);
              end
              initial #1 disable t.P.B;
            endmodule
        )") == "after B 1\n");
    }
}

// LRM 9.6.2: disabling a named block ends "all activities enabled within the named
// block", and a named `fork` is a block whose activity is its children. `disable F`
// used to walk an empty list, so it was a silent no-op from inside the fork and from
// another process alike, and the join waited out every child. A child is now an
// activation of each targeted block it was forked inside, linked when it is spawned,
// so a child that is only queued (join_none, join_any) is ended too. Oracle: iverilog
// 13 on every design here.
TEST_CASE("disable of a named fork ends its children") {
    SUBCASE("from one of its own branches, join") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        #50 $display("A alive %0t", $time);
                        #5 disable F;
                    join
                    $display("after F %0t", $time);
                end
            endmodule
        )") == "after F 5\n");
    }
    SUBCASE("from another process, join") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        #50 $display("A alive %0t", $time);
                        #60 $display("B alive %0t", $time);
                    join
                    $display("after F %0t", $time);
                end
                initial #5 disable t.F;
            endmodule
        )") == "after F 5\n");
    }
    SUBCASE("join_any: the children still running are ended") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        #50 $display("A alive %0t", $time);
                        #5 $display("B done %0t", $time);
                    join_any
                    $display("after F %0t", $time);
                    #5 disable F;
                    #100 $display("end %0t", $time);
                end
            endmodule
        )") == "B done 5\nafter F 5\nend 110\n");
    }
    SUBCASE("join_any, disabled from another process while the parent has moved on") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        #50 $display("A alive %0t", $time);
                        #5 $display("B done %0t", $time);
                    join_any
                    $display("after F %0t", $time);
                    #200 $display("end %0t", $time);
                end
                initial #10 disable t.F;
            endmodule
        )") == "B done 5\nafter F 5\nend 205\n");
    }
    SUBCASE("join_none, from the parent and from another process") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        #50 $display("A alive %0t", $time);
                    join_none
                    $display("after F %0t", $time);
                    #5 disable F;
                    #100 $display("end %0t", $time);
                end
            endmodule
        )") == "after F 0\nend 105\n");
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        #50 $display("A alive %0t", $time);
                    join_none
                    $display("after F %0t", $time);
                    #100 $display("end %0t", $time);
                end
                initial #5 disable t.F;
            endmodule
        )") == "after F 0\nend 100\n");
    }
    SUBCASE("a child that has not started yet never runs") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        $display("child ran %0t", $time);
                    join_none
                    disable F;
                    #10 $display("end %0t", $time);
                end
            endmodule
        )") == "end 10\n");
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        begin #5 $display("child ran %0t", $time); end
                    join_none
                    #1 disable F;
                    #10 $display("end %0t", $time);
                end
            endmodule
        )") == "end 11\n");
    }
    SUBCASE("a child parked on an event is not woken by it afterwards") {
        CHECK(run_capture(R"(
            module t;
                event e;
                initial begin
                    fork : F
                        @e $display("A woke");
                        #5 $display("B done %0t", $time);
                    join_any
                    disable F;
                    #1 -> e;
                    #10 $display("end %0t", $time);
                end
            endmodule
        )") == "B done 5\nend 16\n");
    }
    SUBCASE("a block that is entered again is disabled again") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    for (int i = 0; i < 2; i++) begin
                        fork : F
                            #50 $display("A alive i=%0d %0t", i, $time);
                            #5 disable F;
                        join
                        $display("after F i=%0d %0t", i, $time);
                    end
                    #100 $display("end %0t", $time);
                end
            endmodule
        )") == "after F i=0 5\nafter F i=1 10\nend 110\n");
    }
    SUBCASE("two instances: each disable reaches its own instance's children") {
        CHECK(run_capture(R"(
            module sub #(parameter D = 5);
                initial begin
                    fork : F
                        #50 $display("%m alive");
                        #D disable F;
                    join
                    $display("%m after %0t", $time);
                end
            endmodule
            module t; sub #(5) a(); sub #(7) b(); endmodule
        )") == "t.a after 5\nt.b after 7\n");
    }
    SUBCASE("a fork nested in a child of the disabled fork") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    fork : F
                        begin
                            fork
                                #50 $display("G alive %0t", $time);
                            join
                            $display("child after inner %0t", $time);
                        end
                        #5 disable F;
                    join
                    $display("after F %0t", $time);
                end
            endmodule
        )") == "after F 5\n");
    }
}

// The sibling construct: a `begin` block with a fork in it. Its children are activity
// within it, so a lexical disable has to end them as well as leave the block, and a
// disable from one of those children, or from another process while the parent is
// parked at the join, ends the whole block.
TEST_CASE("disable of a begin block ends the children forked inside it") {
    SUBCASE("lexically, from the parent") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    begin : B
                        fork
                            #50 $display("child alive %0t", $time);
                        join_none
                        #5 disable B;
                        $display("not reached");
                    end
                    $display("after B %0t", $time);
                    #100 $display("end %0t", $time);
                end
            endmodule
        )") == "after B 5\nend 105\n");
    }
    SUBCASE("from a forked child, the parent parked at the join") {
        CHECK(run_capture(R"(
            module t;
                initial begin
                    begin : B
                        fork
                            #5 disable B;
                            #50 $display("A alive %0t", $time);
                        join
                        $display("not reached %0t", $time);
                    end
                    $display("after B %0t", $time);
                end
            endmodule
        )") == "after B 5\n");
    }
    SUBCASE("from another process, the parent parked at the join") {
        CHECK(run_capture(R"(
            module t;
                initial begin : P
                    begin : B
                        #1;
                        fork
                            #50 $display("A alive %0t", $time);
                        join
                        $display("not reached %0t", $time);
                    end
                    $display("after B %0t", $time);
                end
                initial #5 disable t.P.B;
            endmodule
        )") == "after B 5\n");
    }
}

// What is still refused is a park the abort cannot claim, or children the block does
// not hold.
TEST_CASE("disable of a block with forked children that park in a call is refused") {
    const LowerResult call_park = lower_text(R"(
        module t;
            task automatic tk(input int n); #n; endtask
            initial begin
                fork : F
                    tk(50);
                    #5 disable F;
                join
            end
        endmodule
    )");
    CHECK_FALSE(call_park.ok);
    CHECK(call_park.diagnostic_text().find("cannot claim that park") != std::string::npos);

    const LowerResult via_call = lower_text(R"(
        module t;
            task automatic spawn; fork #50 $display("x"); join_none endtask
            initial begin : B
                spawn();
                #5;
            end
            initial #1 disable B;
        endmodule
    )");
    CHECK_FALSE(via_call.ok);
    CHECK(via_call.diagnostic_text().find("calls a subroutine that forks") != std::string::npos);
}

// A `join` / `join_any` child runs INLINE at the spawn, with the parent on the stack and
// not yet parked. If that child disables a block the parent is an occupant of, the
// force-wake used to push the parent's handle while it was running, and the drain
// resumed it a second time (a crash, or a hang). The parent now holds its scheduled
// flag across the inline run, so the wake stands down, only the mark lands, and the
// parent leaves the block at the poll after the fork. Oracle: iverilog 13 on each.
TEST_CASE("a fork child that disables its parent's block before it suspends") {
    SUBCASE("join, the parent in a begin block") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin
                begin : B
                  fork
                    disable B;
                    #5 $display("FAILED: sibling alive");
                  join
                  $display("FAILED: not reached");
                end
                $display("after B %0t", $time);
              end
              initial #10 $display("end %0t", $time);
            endmodule
        )") == "after B 0\nend 10\n");
    }
    SUBCASE("join_any") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin
                begin : B
                  fork
                    #5 $display("FAILED: sibling alive");
                    disable B;
                  join_any
                  $display("FAILED: not reached");
                end
                $display("after B %0t", $time);
              end
              initial #10 $display("end %0t", $time);
            endmodule
        )") == "after B 0\nend 10\n");
    }
    SUBCASE("the parent is a task activation") {
        CHECK(run_capture_finish(R"(
            module t;
              task automatic run();
                begin : B
                  fork
                    disable B;
                    #5 $display("FAILED: sibling alive");
                  join
                  $display("FAILED: not reached");
                end
                $display("after B %0t", $time);
              endtask
              initial run();
              initial #10 $display("end %0t", $time);
            endmodule
        )") == "after B 0\nend 10\n");
    }
    SUBCASE("the block is the procedure's outermost block") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin : P
                fork
                  disable P;
                join
                $display("FAILED: not reached");
              end
              initial #10 $display("end %0t", $time);
            endmodule
        )") == "end 10\n");
    }
    SUBCASE("a grandchild, run inline inside a child that is itself running inline") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin
                fork : F
                  begin
                    fork
                      disable F;
                    join
                    $display("FAILED: child continued");
                  end
                  #5 $display("FAILED: sibling alive");
                join
                $display("after F %0t", $time);
              end
              initial #10 $display("end %0t", $time);
            endmodule
        )") == "after F 0\nend 10\n");
    }
    SUBCASE("the parent had waited before it forked") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin
                #1;
                begin : B
                  fork
                    disable B;
                    #5 $display("FAILED: sibling alive");
                  join
                  $display("FAILED: not reached");
                end
                $display("after B %0t", $time);
              end
              initial #10 $display("end %0t", $time);
            endmodule
        )") == "after B 1\nend 10\n");
    }
}

// A targeted block keeps this activation's node on its occupant list until its END
// block unlinks it. Every exit that skips that block (a `disable` of an outer block, a
// `break` / `continue` out of a loop it is in, a `return`, and every abort, which goes
// straight to the epilogue) left the node linked. The frame was then freed or entered
// again, and the next walk of the list followed a dangling pointer (a crash), went round
// a cycle (a hang), or woke the process that had since moved on. Each exit now unlinks
// the nodes it passes, innermost first. Oracle: iverilog 13, except where noted.
TEST_CASE("an exit that skips a block's end takes the activation off its list") {
    SUBCASE("a fork child ended while parked inside its own block, by a sibling") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin
                for (int i = 0; i < 3; i++) begin : B
                  fork
                    begin : C
                      #10;
                      if (i != 0) disable C;
                      $display("i=%0d C body after #10 at %0t", i, $time);
                      #10;
                    end
                    #5 if (i == 0) disable B;
                  join
                  $display("after iteration %0d at %0t", i, $time);
                end
                $display("done at %0t", $time);
              end
            endmodule
        )") == "after iteration 1 at 15\nafter iteration 2 at 25\ndone at 25\n");
    }
    SUBCASE("a fork child that ends its own enclosing block from inside a nested one") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin
                for (int i = 0; i < 3; i++) begin : B
                  fork
                    begin : C
                      #5;
                      if (i == 0) disable B;
                      if (i != 0) disable C;
                      #10;
                    end
                  join
                  $display("after iteration %0d at %0t", i, $time);
                end
                $display("done at %0t", $time);
              end
            endmodule
        )") == "after iteration 1 at 10\nafter iteration 2 at 15\ndone at 15\n");
    }
    SUBCASE("`disable fork` of a child parked inside its own block") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin
                for (int i = 0; i < 3; i++) begin
                  fork
                    begin : C
                      #10;
                      if (i != 0) disable C;
                      #10;
                    end
                  join_none
                  #5 if (i == 0) disable fork;
                  wait fork;
                  $display("after iteration %0d at %0t", i, $time);
                end
                $display("done at %0t", $time);
              end
            endmodule
        )") == "after iteration 0 at 5\nafter iteration 1 at 15\nafter iteration 2 at 25\ndone at 25\n");
    }
    SUBCASE("a structured exit to an outer block from inside an inner remotely-named one") {
        CHECK(run_capture_finish(R"(
            module t;
              int i;
              initial begin : P
                for (i = 0; i < 3; i++) begin : B
                  begin : C
                    #5;
                    if (i == 0) disable B;
                    #10;
                  end
                end
                $display("done at %0t", $time);
              end
              initial begin
                #12 disable t.P.B.C;
                $display("remote disable ran at %0t", $time);
              end
            endmodule
        )") == "remote disable ran at 12\ndone at 27\n");
    }
    SUBCASE("a remote disable of an outer block while the process is parked in an inner one") {
        CHECK(run_capture_finish(R"(
            module t;
              initial begin : P
                begin : OUT
                  begin : IN
                    #10;
                  end
                  #10 $display("FAILED: OUT continued");
                end
                $display("after OUT %0t", $time);
                #100 $display("end %0t", $time);
              end
              initial begin #5 disable t.P.OUT; #2 disable t.P.OUT.IN; end
            endmodule
        )") == "after OUT 5\nend 105\n");
    }
    SUBCASE("a `return` from a task's block") {
        CHECK(run_capture_finish(R"(
            module t;
              task automatic tk(input int i);
                begin : B
                  if (i == 0) return;
                  if (i == 2) begin #5 disable B; end
                  #10 $display("FAILED: tk %0d survived at %0t", i, $time);
                end
              endtask
              initial begin
                tk(0);
                fork tk(1); join_none
                #1;
                tk(2);
                #10 $display("end %0t", $time);
              end
            endmodule
        )") == "end 16\n");
    }
    SUBCASE("a `continue` out of a block that a later disable names") {
        CHECK(run_capture_finish(R"(
            module t;
              int i;
              initial begin : P
                for (i = 0; i < 3; i++) begin : L
                  begin : B
                    #5;
                    if (i == 0) continue;
                    #10;
                  end
                end
                $display("after loop %0t", $time);
                #100 $display("end %0t", $time);
              end
              initial #12 disable t.P.L.B;
            endmodule
        )") == "after loop 27\nend 127\n");
    }
    // LRM 12.8 ends the loop at the `break`, and 9.6.2 makes the later `disable` of a
    // block that is not executing a no-op. iverilog 13 prints a second "after loop 42"
    // for this design, which contradicts both clauses, so the expected value is the LRM's.
    SUBCASE("a `break` out of a block that a later disable names") {
        CHECK(run_capture_finish(R"(
            module t;
              int i;
              initial begin : P
                for (i = 0; i < 3; i++) begin : L
                  begin : B
                    #5;
                    if (i == 0) break;
                    #10;
                  end
                end
                $display("after loop %0t", $time);
                #100 $display("end %0t", $time);
              end
              initial #12 disable t.P.L.B;
            endmodule
        )") == "after loop 5\nend 105\n");
    }
}

// LRM 16.4.4: disabling the outermost scope of a procedure drops its pending deferred
// reports. A fork child that does it (an activation of that block, with no region of its
// own to leave) skipped the flush, and the report matured after the procedure had ended.
// A deferred assertion's action is a severity task, whose message goes to stderr. No
// oracle: iverilog does not implement deferred assertions.
TEST_CASE("a fork child's disable of the outermost block drops its deferred reports") {
    const test::DesignRun dropped = test::run_design_captured(R"(
        module t;
          bit a = 0;
          initial begin : P
            #5;
            assert #0 (a) else $error("pending report of P not flushed");
            fork
              #0 disable P;
            join
            $display("FAILED: not reached");
          end
          initial #10 $display("end %0t", $time);
        endmodule
    )");
    CHECK(dropped.out == "end 10\n");
    CHECK(dropped.err.find("not flushed") == std::string::npos);

    // Without the disable the same report matures, so the case above is a drop and not
    // a report that never existed.
    const test::DesignRun matured = test::run_design_captured(R"(
        module t;
          bit a = 0;
          initial begin : P
            #5;
            assert #0 (a) else $error("pending report of P matured");
            fork
              #0 ;
            join
            #1 $display("P done %0t", $time);
          end
          initial #10 $display("end %0t", $time);
        endmodule
    )");
    CHECK(matured.out == "P done 6\nend 10\n");
    CHECK(matured.err.find("matured") != std::string::npos);
}

// LRM 9.6.2: a `disable` ends the activity of a block once, at the instant it runs. A `#delay`
// park is resumed by a wheel timer whose expiry only QUEUES the activation, so a `disable` that
// runs between that expiry and the activation's own resume finds its target already queued and
// must leave it so. It read the activation's scheduled flag instead, found it clear in a body
// that had never waited on an event, and queued the activation a second time. The first resume
// ran the body on; the second resumed a coroutine that had finished (a crash) or one that had
// parked again (its next `#delay` ended early). tests/lrm/disable/same_time_step has the
// `disable` of a block.
//
// The disablers are armed on both sides of the target's timer. The LRM leaves the order of
// processes that wake in one time step open (4.7), and the wheel fires timers of one tick last
// armed first, so one of them runs ahead of the target whichever way the order falls. Each design
// therefore has two legal outputs, and the test accepts both: the target runs first (the disable
// then ends a block it is parked in), or a disabler does (the target never reaches the code the
// block is disabled out of).
TEST_CASE("a disable that runs after its target's timer expired wakes the target once") {
    SUBCASE("process::kill") {
        const test::DesignRun run = test::run_design_captured(R"(
            module t;
              process p;
              initial #1 p.kill();
              initial begin
                p = process::self();
                #1 $display("P in %0t", $time);
                #5 $display("P never");
              end
              initial #1 p.kill();
              initial #10 $display("end");
            endmodule
        )");
        CHECK(test::design_exit_code(run) == 0);
        CHECK_MESSAGE((run.out == "end\n" || run.out == "P in 1\nend\n"), run.out);
    }

    // The parent arms its `#1` after the child has armed its own (the `#0` lets the child run
    // first), so the parent's `disable fork` can run with the child's timer already expired.
    SUBCASE("disable fork") {
        const test::DesignRun run = test::run_design_captured(R"(
            module t;
              initial begin : P
                fork
                  begin
                    #1 $display("C in %0t", $time);
                    #5 $display("C never");
                  end
                join_none
                #0;
                #1 disable fork;
                $display("after disable fork %0t", $time);
              end
              initial #10 $display("end");
            endmodule
        )");
        CHECK(test::design_exit_code(run) == 0);
        CHECK_MESSAGE((run.out == "after disable fork 1\nend\n" || run.out == "C in 1\nafter disable fork 1\nend\n"),
                      run.out);
    }
}

// LRM 16.4.4: disabling the OUTERMOST scope of a procedure flushes its deferred report queue;
// "disabling a task or a non-outermost scope of a procedure does not cause flushing of any
// pending reports". Both directions, for every deferred statement the LRM defines (16.4:
// assert, assume and cover, each in its `#0` and `final` form), from another process. The
// disabler waits out the target's own time step with `#0`, so the statement has executed and
// its report is pending when the `disable` runs. Not a bug fix: these forms were already
// right, and the test pins them (LRM-derived; no oracle implements deferred assertions).
TEST_CASE("a disable flushes a deferred report only at the outermost scope, for every deferred statement") {
    struct Kind {
        std::string name;
        std::string stmt;
    };
    const Kind kinds[] = {
        { "assert #0", R"(assert #0 (x) else $error("late report");)" },
        { "assert final", R"(assert final (x) else $error("late report");)" },
        { "assume #0", R"(assume #0 (x) else $error("late report");)" },
        { "assume final", R"(assume final (x) else $error("late report");)" },
        { "cover #0", R"(cover #0 (!x) $info("late report");)" },
        { "cover final", R"(cover final (!x) $info("late report");)" },
    };

    for (const Kind& k : kinds) {
        CAPTURE(k.name);
        // The design text with the statement under test spliced in at STMT.
        const auto with_stmt = [&](std::string text) {
            text.replace(text.find("STMT"), 4, k.stmt);
            return text;
        };

        // B is nested in P: not the outermost scope, so the report survives the disable.
        const test::DesignRun nested = test::run_design_captured(with_stmt(R"(
            module t;
              logic x = 0;
              initial begin : P
                begin : B
                  #1 STMT
                  #5 $display("never");
                end
                $display("after B %0t", $time);
              end
              initial begin #1; #0; disable t.P.B; end
              initial #10 $display("end");
            endmodule
        )"));
        CHECK(nested.out == "after B 1\nend\n");
        CHECK_MESSAGE(occurrences(nested.err, "late report") == 1, nested.err);

        // P is the outermost scope: its pending report is dropped.
        const test::DesignRun outer = test::run_design_captured(with_stmt(R"(
            module t;
              logic x = 0;
              initial begin : P
                #1 STMT
                #5 $display("never");
              end
              initial begin #1; #0; disable t.P; $display("disabled %0t", $time); end
              initial #10 $display("end");
            endmodule
        )"));
        CHECK(outer.out == "disabled 1\nend\n");
        CHECK_MESSAGE(occurrences(outer.err, "late report") == 0, outer.err);

        // Without the disable the same report matures, so the drop above is a drop and not a
        // statement that never reported.
        const test::DesignRun kept = test::run_design_captured(with_stmt(R"(
            module t;
              logic x = 0;
              initial begin : P
                #1 STMT
                #5 $display("never");
              end
              initial begin #1; #0; $display("not disabled %0t", $time); end
              initial #10 $display("end");
            endmodule
        )"));
        CHECK(kept.out == "not disabled 1\nnever\nend\n");
        CHECK_MESSAGE(occurrences(kept.err, "late report") == 1, kept.err);
    }
}

// The same rule for a process parked on an event control or a `wait` inside the disabled
// block. It resumes, so 16.4.2's first flush point could be read to apply, but 16.4.4 says in
// so many words that disabling a non-outermost scope does not flush, and the process is
// leaving the block because of the disable, not because its event occurred: the report stays.
// The outermost scope still drops it. (docs/LRM_NOTES.md, note 54.) LRM-derived.
TEST_CASE("a disabled block's process parked on an event keeps its pending report unless it is the outermost") {
    SUBCASE("an event control in a nested block") {
        const test::DesignRun run = test::run_design_captured(R"(
            module t;
              logic x = 0; event e;
              initial begin : P
                begin : B
                  assert #0 (x) else $error("kept");
                  @(e);
                  $display("never");
                end
                $display("after B %0t", $time);
              end
              initial begin #0; disable t.P.B; end
            endmodule
        )");
        CHECK(run.out == "after B 0\n");
        CHECK_MESSAGE(occurrences(run.err, "kept") == 1, run.err);
    }

    SUBCASE("a wait statement in a nested block") {
        const test::DesignRun run = test::run_design_captured(R"(
            module t;
              logic x = 0, go = 0;
              initial begin : P
                begin : B
                  assert #0 (x) else $error("kept");
                  wait (go);
                  $display("never");
                end
                $display("after B %0t", $time);
              end
              initial begin #0; disable t.P.B; end
            endmodule
        )");
        CHECK(run.out == "after B 0\n");
        CHECK_MESSAGE(occurrences(run.err, "kept") == 1, run.err);
    }

    SUBCASE("the outermost scope") {
        const test::DesignRun run = test::run_design_captured(R"(
            module t;
              logic x = 0; event e;
              initial begin : P
                assert #0 (x) else $error("dropped");
                @(e);
                $display("never");
              end
              initial begin #0; disable t.P; end
            endmodule
        )");
        CHECK(run.out.empty());
        CHECK_MESSAGE(occurrences(run.err, "dropped") == 0, run.err);
    }
}

// The counter that drops a pending report belongs to the instance whose procedure holds
// the assertion, whichever instance's code disables the procedure (LRM 16.4.4).
TEST_CASE("a disable from another instance drops the deferred reports of the procedure") {
    const test::DesignRun dropped = test::run_design_captured(R"(
        module child;
          bit a = 0;
          initial begin : P
            #5;
            assert #0 (a) else $error("pending report of child.P");
            #20 $display("FAILED: P not disabled");
          end
        endmodule
        module t;
          child c();
          initial begin
            #5;
            fork #0 ; join
            disable c.P;
          end
          initial #10 $display("end %0t", $time);
        endmodule
    )");
    CHECK(dropped.out == "end 10\n");
    CHECK(dropped.err.find("pending report") == std::string::npos);
}

// The children of a fork a block holds are ended with it only when the fork is lexically
// inside the block. One reached through a virtual call (any override in the design may
// be the one that runs) or a randsequence production (lowered to a function of its own)
// is not, so a disable of such a block is refused rather than left to run on.
TEST_CASE("disable of a block that may fork through a virtual call or a randsequence is refused") {
    const std::string classes = R"(
        class Base; virtual task start(); endtask endclass
        class Spawner extends Base;
          virtual task start();
            fork #50 $display("grandchild"); join_none
          endtask
        endclass
        class Quiet extends Base;
          virtual task start(); #1; endtask
        endclass
    )";
    const LowerResult virt    = lower_text(classes + R"(
        module t;
          Base h;
          Spawner s = new;
          initial begin
            h = s;
            begin : B
              h.start();
              #10;
            end
          end
          initial #5 disable t.B;
        endmodule
    )");
    CHECK_FALSE(virt.ok);
    CHECK(virt.diagnostic_text().find("calls a subroutine that forks") != std::string::npos);

    const LowerResult rs = lower_text(R"(
        module t;
          initial begin : P
            begin : B
              randsequence (main)
                main : { fork #50 $display("production child"); join_none };
              endsequence
              #10;
            end
          end
          initial #5 disable t.P.B;
        endmodule
    )");
    CHECK_FALSE(rs.ok);
    CHECK(rs.diagnostic_text().find("calls a subroutine that forks") != std::string::npos);

    // A virtual call is not refused when no virtual method of the design forks or parks. (The
    // override once delayed, which is a time-consuming task call and is refused as such.)
    const LowerResult quiet = lower_text(R"(
        class Base; virtual task start(); endtask endclass
        class Quiet extends Base;
          virtual task start(); $display("quiet"); endtask
        endclass
        module t;
          Base h;
          Quiet q = new;
          initial begin
            h = q;
            begin : B
              h.start();
              #10;
            end
          end
          initial #5 disable t.B;
        endmodule
    )");
    CHECK_MESSAGE(quiet.ok, quiet.diagnostic_text());
}

// -- foreach (12.7.3). Oracle: iverilog. --

// foreach lowers to nested Loop instructions, one per iterated dimension.
TEST_CASE("foreach lowers to a Loop instruction") {
    const LowerResult r = lower_text(R"(
        module m;
            integer a [0:1][0:2];
            initial foreach (a[i, j]) $display("%0d %0d", i, j);
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Loop));
}

// With every loop variable omitted the LRM does not define the loop (12.7.3);
// Clotho runs it zero times, as iverilog and Verilator do, and warns.
TEST_CASE("foreach with no loop variables never runs its body and warns") {
    const char*       src = R"(
        module m;
            int d[]; int q[$]; int f[3]; int g[2][3];
            initial begin
                d = new[2];
                foreach (d[]) $display("dyn");
                foreach (q[]) $display("queue");
                foreach (f[]) $display("fixed");
                foreach (g[ , ]) $display("2-D");
                $display("done");
            end
        endmodule
    )";
    const LowerResult r   = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    size_t warnings = 0;
    for (const Diagnostic& d : r.diagnostics) {
        warnings += d.code == "W0001" ? 1 : 0;
    }
    CHECK(warnings == 4);
    CHECK(run_capture(src) == "done\n");
}

// `lhs = repeat (n) @e rhs` (LRM 9.4.5) counts trigger occurrences in a cell of
// its own, so two activations waiting on the same edge resume at their own
// counts rather than whichever finished first.
TEST_CASE("an intra-assignment repeat count is per-activation") {
    const std::string out = run_capture_finish(R"(
        module m;
            reg clk = 0;
            int x, y, v;
            always #1 clk = ~clk;
            task automatic grab(input int n, output int t);
                v = repeat (n) @(posedge clk) 7;
                t = $time;
            endtask
            initial begin
                fork grab(1, x); grab(3, y); join
                $display("%0d %0d", x, y);
                $finish;
            end
        endmodule
    )");
    CHECK(out == "1 5\n");
}

// A process has no frame, so its loop cells stay module signals and the emitted
// IR is unchanged: the loop below is the only one in the design whose counter
// needs storage, and it still resolves through a Signal, not a Local.
TEST_CASE("a process-level repeat still uses module-signal storage") {
    const LowerResult r = lower_text(R"(
        module m;
            int s;
            initial repeat (4) s = s + 1;
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(any_process_has_tag(*r.module, ir::Inst::Tag::Signal));
    CHECK_FALSE(any_process_has_tag(*r.module, ir::Inst::Tag::Local));
}

// A temporary's stack slot is reused by every iteration. Each design needs several times the
// usual 8 MB main-thread stack if an iteration keeps its slot.
TEST_CASE("a loop that calls a struct-returning function does not grow the stack") {
    CHECK(test::run_design_subprocess(R"(
        module t;
          typedef struct { int a[64]; } S;
          S s;
          function automatic S mk(int i);
            S q;
            q.a[3] = i;
            return q;
          endfunction
          initial begin
            for (int i = 0; i < 100000; i++) s = mk(i);
            $display("%0d", s.a[3]);
          end
        endmodule
    )") == "99999\n");
}

TEST_CASE("a loop that formats a string does not grow the stack") {
    CHECK(test::run_design_subprocess(R"(
        module t;
          int x;
          string s;
          function automatic void loop(int k);
            for (int i = 0; i < k; i++) $sformat(s, "%0d %0d %0d", i, x, i);
          endfunction
          initial begin
            loop(200000);
            $display("%s", s);
          end
        endmodule
    )") == "199999 0 199999\n");
}

// Also in a constant function and in one nothing calls, and for a variable that is skipped.
TEST_CASE("foreach with more loop variables than dimensions is illegal (12.7.3)") {
    for (const char* const body :
         { "initial foreach (a[, j]) $display(j);",
           "initial foreach (a[i, ]) $display(i);",
           "typedef enum logic { X, Y } e_t; e_t e[2]; initial foreach (e[i, j]) $display(j);",
           "function int f(); foreach (a[i, j]) f++; endfunction localparam int P = f(); initial $display(P);",
           "task t(); foreach (h[i, j]) $display(i); endtask" }) {
        const LowerResult r =
          lower_text(std::format("module m; class C; endclass real a[2]; C h[2]; {} endmodule", body));
        INFO(body);
        clotho::test::check_error(r, ErrorReason::Illegal, "too many loop variables");
    }
}

// Stepping past INT32_MAX or INT32_MIN in a constant foreach must not overflow int32_t.
TEST_CASE("constant foreach at int32 bounds matches run time (LRM 12.7.3)") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int f_asc_max();  bit a[2147483646:2147483647]; int n = 0; foreach (a[i]) n += (i == 2147483647 ? 10 : 1); return n; endfunction
            function automatic int f_desc_max(); bit a[2147483647:2147483646]; int n = 0; foreach (a[i]) n += (i == 2147483646 ? 10 : 1); return n; endfunction
            function automatic int f_asc_min();  bit a[-2147483648:-2147483647]; int n = 0; foreach (a[i]) n += (i == -2147483648 ? 10 : 1); return n; endfunction
            function automatic int f_desc_min(); bit a[-2147483647:-2147483648]; int n = 0; foreach (a[i]) n += (i == -2147483648 ? 10 : 1); return n; endfunction
            function automatic int f_one_max();  bit a[2147483647:2147483647]; int n = 0; foreach (a[i]) n++; return n; endfunction
            function automatic int f_one_min();  bit a[-2147483648:-2147483648]; int n = 0; foreach (a[i]) n++; return n; endfunction
            function automatic int f_2d();       bit a[2147483646:2147483647][0:1]; int n = 0; foreach (a[i, j]) n++; return n; endfunction

            localparam int A1 = f_asc_max(), A2 = f_desc_max(), A3 = f_asc_min();
            localparam int A4 = f_desc_min(), A5 = f_one_max(), A6 = f_one_min(), A7 = f_2d();
            initial begin
                $display("c=%0d %0d %0d %0d %0d %0d %0d", A1, A2, A3, A4, A5, A6, A7);
                $display("r=%0d %0d %0d %0d %0d %0d %0d",
                         f_asc_max(), f_desc_max(), f_asc_min(), f_desc_min(),
                         f_one_max(), f_one_min(), f_2d());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "c=11 11 11 11 1 1 4\nr=11 11 11 11 1 1 4\n");
}
