#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "ir/Jit.h"

using namespace clotho;

// Clocking blocks per LRM 14. A clocking block is one Observed-region process
// (LRM 4.4.2.5) that, at each clocking event, updates the sampled value of every
// input clockvar and then triggers the event named by the block -- in that order,
// which is what LRM 14.13 guarantees to a process waiting on the block.
//
// Two things are observable and are what these check:
//
//  * WHICH value a clockvar holds. An input skew of `#1step` (the LRM 14.4
//    default) samples the value the signal held immediately before the edge, so a
//    write in the edge's own time slot is NOT seen; an explicit `#0` skew samples
//    in the Observed region and IS. The pair of tests below differ in exactly that
//    one token and print different values.
//  * WHEN a `@(cb)` waiter runs: after the Active region work of the same time
//    slot, because the trigger happens in Observed (LRM 14.10).
//
// Only input clockvars are lowered so far; a synchronous drive (LRM 14.16) is
// refused loudly, as is every skew other than `#1step` / `#0` -- see the refusal
// tests at the bottom.

namespace {

// JIT-run a design and capture stdout (mirrors program_test.cpp).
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
// `needle`.
void check_rejected(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find(needle) != std::string::npos, r.diagnostic_text());
}

} // namespace

// -- Input sampling ---------------------------------------------------------

// A block-level `default input` item supplies the skew for an item that does not
// write its own (LRM 14.3), and the per-item skew overrides it. `a` takes the
// block default `#0` and sees the same-slot write; `b` overrides back to `#1step`
// and does not.
TEST_CASE("a per-item skew overrides the block default skew") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          bit a = 0, b = 0;
          clocking cb @(posedge clk);
            default input #0;
            input a;
            input #1step b;
          endclocking
          always #5 clk = ~clk;
          initial #5 begin a = 1; b = 1; end
          always @(cb) $display("[%0t] a=%b b=%b", $time, cb.a, cb.b);
          initial #16 $finish;
        endmodule
    )") == "[5] a=1 b=0\n[15] a=1 b=1\n");
}

// -- Scheduling -------------------------------------------------------------

// Two blocks over one signal, each with its own clocking event (LRM 14.6 / 14.13:
// "each clocking block samples the corresponding signal with its own clocking
// event"). The negedge block sees a value the posedge block never does.
TEST_CASE("two clocking blocks sample one signal on their own events") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          int unsigned v = 0;
          clocking cp @(posedge clk); input v; endclocking
          clocking cn @(negedge clk); input v; endclocking
          always #5 clk = ~clk;
          initial begin #4 v = 1; #4 v = 2; #4 v = 3; end
          always @(cp) $display("[%0t] POS cp.v=%0d", $time, cp.v);
          always @(cn) $display("[%0t] NEG cn.v=%0d", $time, cn.v);
          initial #21 $finish;
        endmodule
    )") == "[5] POS cp.v=1\n[10] NEG cn.v=2\n[15] POS cp.v=3\n[20] NEG cn.v=3\n");
}

// -- What is refused, and loudly ---------------------------------------------

// A nonzero output skew drives "in the Re-NBA region of a future time step" (LRM
// 14.16), which needs a scheduled maturation rather than this block's own event.
TEST_CASE("a nonzero output skew is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, d = 0;
          clocking cb @(posedge clk); output #2 d; endclocking
          initial #1 $finish;
        endmodule
    )",
                   "output skew other than `#0`");
}

// LRM 14.16: a net target needs a `'z`-initialized (strong1, strong0) driver of
// its own, resolved against the net's other drivers.
TEST_CASE("a clocking block output on a net is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0;
          wire d;
          clocking cb @(posedge clk); output d; endclocking
          initial #1 $finish;
        endmodule
    )",
                   "clocking block output on a net is not supported");
}

// LRM 14.16: `cb.sig <= ##n expr` postpones the drive by n cycles of the
// clockvar's own clocking block.
TEST_CASE("a cycle delay on a synchronous drive is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, d = 0;
          default clocking cb @(posedge clk); output d; endclocking
          initial begin @(cb); cb.d <= ##1 1'b1; end
        endmodule
    )",
                   "cycle delay on a synchronous drive is not supported");
}

// LRM 14.16 allows a bit-select or slice as the drive target; the pending value
// here is one whole-signal store, so a partial drive is refused.
TEST_CASE("a synchronous drive of a bit-select is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0;
          logic [3:0] nib = 0;
          clocking cb @(posedge clk); output nib; endclocking
          initial begin @(cb); cb.nib[0] <= 1'b1; end
        endmodule
    )",
                   "bit-select or slice of a clockvar is not supported");
}

// -- Global clocking (LRM 14.14) and a block as an assertion clock ----------

// `global clocking` declares the event `$global_clock` names (LRM 14.14). Waiting on
// it is waiting on that block's clocking event, and using it as an assertion's
// leading clock is the same substitution LRM 16.16(a) makes for a default clocking:
// the assertion is clocked on the block's own posedge, so the antecedent matches at
// 5 and the obligation fails at 15.
TEST_CASE("global clocking supplies $global_clock as an event and an assertion clock") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          bit a = 0, b = 0;
          global clocking gc @(posedge clk); endclocking
          always #5 clk = ~clk;
          always @($global_clock) $display("[%0t] tick", $time);
          ap: assert property (@($global_clock) a |=> b) else $display("[%0t] FAIL", $time);
          initial begin
            a = 1;
            #7 a = 0;
            #14 $finish;
          end
        endmodule
    )") == "[5] tick\n[15] tick\n[15] FAIL\n");
}

// An input skew of `#N` samples the value the signal held N time units before the
// clocking event (LRM 14.13), which is not knowable when the edge arrives.
TEST_CASE("a nonzero input skew other than 1step is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, d = 0;
          clocking cb @(posedge clk); input #3 d; endclocking
          initial #1 $finish;
        endmodule
    )",
                   "input skew other than `#1step` or `#0`");
}

// An edge-based skew (LRM 14.4) samples on a named edge of the clocking signal,
// which is a second event for the block to step on.
TEST_CASE("an edge-based skew is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, d = 0;
          clocking cb @(posedge clk); input posedge d; endclocking
          initial #1 $finish;
        endmodule
    )",
                   "edge-based clocking skew is not supported");
}

// The Observed body detects its own edge from a one-slot history of the clocking
// signal, which a level-sensitive clock has no single answer for.
TEST_CASE("a level-sensitive clocking event is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, d = 0;
          clocking cb @(clk); input d; endclocking
          initial #1 $finish;
        endmodule
    )",
                   "clocking event must be a posedge or a negedge");
}

TEST_CASE("a multi-signal clocking event is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, clk2 = 0, d = 0;
          clocking cb @(posedge clk or posedge clk2); input d; endclocking
          initial #1 $finish;
        endmodule
    )",
                   "only a single-signal clocking event is supported");
}

// LRM 14.5 allows a slice or concatenation of signals as a clocking item. The
// sample is one whole-signal copy, so only a whole signal is supported.
TEST_CASE("a concatenation clocking item is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, a = 0, b = 0;
          clocking cb @(posedge clk); input d = {a, b}; endclocking
          initial #1 $finish;
        endmodule
    )",
                   "bound to an expression rather than to a signal");
}

// LRM 14.3 admits an assertion_item_declaration as a clocking item; LRM 16.16(b)
// then gives it the block's event as its leading clocking event, which nothing
// here implements.
TEST_CASE("a sequence declared inside a clocking block is refused") {
    check_rejected(R"(
        module t;
          bit clk = 0, d = 0;
          clocking cb @(posedge clk);
            input d;
            sequence s; d; endsequence
          endclocking
          initial #1 $finish;
        endmodule
    )",
                   "declared inside a clocking block is not supported");
}

// -- Cycle delays (LRM 14.11) -----------------------------------------------

// The idiom the two halves exist for: advance a cycle, drive, advance, drive. The
// cycle delay lands the process at the clocking event and the drive then matures in
// that same event's Re-NBA region.
TEST_CASE("a cycle delay and a synchronous drive compose") {
    CHECK(run_capture(R"(
        module t;
          bit clk = 0;
          logic [3:0] d = 0;
          default clocking cb @(posedge clk); output d; endclocking
          always #5 clk = ~clk;
          initial begin
            ##1;
            cb.d <= 4'h1;
            ##1;
            cb.d <= 4'h2;
          end
          always @(d) $display("[%0t] d=%h", $time, d);
          initial #26 $finish;
        endmodule
    )") == "[5] d=1\n[15] d=2\n");
}

// A block Clotho refuses has no state for its readers, which is the same gap and not a
// fault of Clotho's.
TEST_CASE("a reader of a refused clocking block is not an internal error") {
    const LowerResult r = lower_text("module m; bit clk; int d;\n"
                                     "  clocking cb @(posedge clk); input negedge d; endclocking\n"
                                     "  initial @(cb) $finish;\n"
                                     "endmodule\n");
    clotho::test::check_error(r, ErrorReason::Unsupported, "reference to a clocking block");
}
