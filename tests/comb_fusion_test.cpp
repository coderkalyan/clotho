#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Codegen.h"
#include "ir/Jit.h"

#include <llvm/Support/raw_ostream.h>

using namespace clotho;

namespace {

// JIT-run a design and return its stdout. The config lets each case pin
// behavior across lowerings (fused / unfused, thunk / coroutine) so the
// comb-fusion work cannot silently change any of them.
std::string run_capture(std::string_view source, ir::SimulationConfig config = {}) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module, nullptr, config);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::string out;
    std::rewind(tmp);
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);
    return out;
}

// Assert the design prints `expected` under every lowering the comb-fusion
// work interacts with.
void check_all_lowerings(std::string_view source, const std::string& expected) {
    CHECK(run_capture(source) == expected);
    CHECK(run_capture(source, { .thunk = false }) == expected);
    CHECK(run_capture(source, { .fuse = false, .thunk = false }) == expected);
}

// check_all_lowerings plus comb fusion off: for the cases where a member run its
// own trigger did not ask for is the thing under test, so the unfused schedule is
// the reference.
void check_with_unfused(std::string_view source, const std::string& expected) {
    check_all_lowerings(source, expected);
    CHECK(run_capture(source, { .comb_fuse = false }) == expected);
}

// Lower to LLVM IR text, for the cases that pin a FUSION DECISION rather than a
// value: a fused group of N > 1 members emits one `.fN` unit, so counting those
// symbols is how a test observes what compute_fusion_groups decided.
std::string emit(std::string_view source, ir::SimulationConfig config = {}) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*r.module, os, config));
    return text;
}

// Count non-overlapping occurrences of `needle` in `hay`.
size_t count_substr(const std::string& hay, std::string_view needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos;
         at        = hay.find(needle, at + needle.size())) {
        ++n;
    }
    return n;
}

} // namespace

// Semantic pins for comb-process fusion (see the comb-fusion design phases).
// Every expected string is oracle-verified against iverilog 13 (2026-07-08,
// byte-identical). These lock in the event-driven behavior that a fused
// static schedule must preserve; they run against every lowering config so a
// regression cannot hide behind a non-default flag.

TEST_CASE("comb fusion: diamond reconvergence settles to final values") {
    // Unequal-depth reconvergent paths (b is 1 assign deep, d is 2). Whether
    // the join glitches mid-instant is scheduler nondeterminism; the settled
    // value is not. A fused topo-order schedule evaluates the join once with
    // final inputs — same settled values.
    static const char* src = R"(
module top;
  reg [7:0] a = 0;
  wire [7:0] b, c, d, e;
  assign b = a + 8'd1;
  assign c = a << 1;
  assign d = c + 8'd3;
  assign e = b ^ d;
  initial begin
    a = 8'd5; #1 $display("%h", e);
    a = 8'd200; #1 $display("%h", e);
  end
endmodule
)";
    check_all_lowerings(src, "0b\n5a\n");
}

TEST_CASE("comb fusion: external observer wakes once per real change") {
    // A process outside any fusable group, sensitive to a mid-chain signal.
    // It must wake exactly once per value change of w2 — including under a
    // fused chain, whose internal stores still service external wait queues —
    // and must NOT wake for the no-change rewrite (a = 1 twice). Counted as a
    // delta from after time 0, so the pin is independent of the LRM-legal
    // time-zero ordering between the observer's first block and the
    // self-start assign evaluations.
    static const char* src = R"(
module top;
  reg [7:0] a = 0;
  wire [7:0] w1, w2, w3;
  assign w1 = a + 8'd1;
  assign w2 = w1 + 8'd1;
  assign w3 = w2 + 8'd1;
  integer cnt = 0, base;
  always @(w2) cnt = cnt + 1;
  initial begin
    #1 base = cnt;
    a = 8'd1; #1;
    a = 8'd1; #1;
    a = 8'd2; #1;
    $display("%0d %0d", cnt - base, w3);
  end
endmodule
)";
    check_all_lowerings(src, "2 5\n");
}

TEST_CASE("comb fusion: $display body keeps per-trigger activation count") {
    // An impure comb body (comb_fuse_verdict: ImpureOp) must never be fused:
    // its activation count is directly observable. One line per real change
    // of the sensitivity set, none for the no-change rewrite of a.
    static const char* src = R"(
module top;
  reg [3:0] a = 0, b = 0;
  wire [3:0] s;
  assign s = a + b;
  always @(a or b) $display("e %0d %0d", a, b);
  initial begin
    #1 a = 4'd1;
    #1 b = 4'd2;
    #1 a = 4'd1;
    #1 $display("s %0d", s);
  end
endmodule
)";
    check_all_lowerings(src, "e 1 0\ne 1 2\ns 3\n");
}

TEST_CASE("comb fusion: narrow explicit sensitivity keeps stale reads") {
    // `always @(a) c = b;` reads b outside its sensitivity (comb_fuse_verdict:
    // ReadOutsideSens — must never be fused). LRM 9.4.2: the process runs only
    // on a-changes, so c holds the b value sampled at the last a-change; a
    // spurious fused run would illegally observe the newer b.
    static const char* src = R"(
module top;
  reg a = 0, b = 0;
  reg c;
  always @(a) c = b;
  initial begin
    #1 b = 1;
    #1 a = 1;
    #1 $display("%b", c);
    #1 b = 0;
    #1 $display("%b", c);
  end
endmodule
)";
    check_all_lowerings(src, "1\n1\n");
}

TEST_CASE("comb fusion: combinational loop settles by re-wake iteration") {
    // q <-> g form an SCC (a latch): excluded from fusion (no topo order);
    // the unfused re-wake-on-change iteration must keep reaching the
    // fixpoint, including holding state after en drops.
    static const char* src = R"(
module top;
  reg en = 0, d = 0;
  wire q, g;
  assign g = en ? d : q;
  assign q = g;
  initial begin
    en = 1; d = 1; #1 $display("%b", q);
    en = 0; #1 d = 0; #1 $display("%b", q);
  end
endmodule
)";
    check_all_lowerings(src, "1\n1\n");
}

// NOTE: multiple continuous drivers on one net (resolution to x, LRM 6.6.1)
// are not a fusion hazard: each driver stages into its own distinct slot
// signal and a single WireRes resolver drives the net, so every process still
// has exactly one write target. No fused group can contain two drivers of the
// same storage — the shared-target hazard is structurally impossible.

// A write reached only through a call is still a write. The pin below is on the
// FUSION DECISION rather than on a settled value, deliberately. A hidden edge that closes a cycle must keep the
// processes on it out of the group, and no value divergence is reachable today
// (a fused cycle would still settle), so manufacturing one would be a lie. What
// this locks is that the wake graph SEES the edge.
TEST_CASE("comb fusion: a write reached only through a call joins the wake graph, "
          "so the loop stops fusing") {
    // A four-process combinational loop whose back edge hides inside a function:
    // `back()` blocking-writes x, so the true graph is
    //   (@w -> x) -> (@x -> y) -> (@y -> z) -> (@z -> back writes x) -> ...
    //
    // Without the function's edge, `@x -> y` and `@y -> z` look like an acyclic
    // chain behind `@w -> x`, Tarjan finds no nontrivial SCC, and the three
    // processes fuse into one `.f3` unit (`@z -> d` has a call and never joins).
    // With it, x, y and z are inside a comb loop, `scc_nontrivial_` excludes them,
    // and re-wake fixpoint iteration handles the loop instead, which is what the
    // unfused schedule always did. `@w -> x` is then alone and forms no group.
    static const char* src = R"(
module top;
  reg [7:0] w = 0, x = 0, y = 0, z = 0;
  integer d = 0;
  function integer back(input [7:0] v);
    if (v < 8'd5) x = v + 8'd1;
    back = 0;
  endfunction
  always @(w) x = w;
  always @(x) y = x;
  always @(y) z = y;
  always @(z) d = back(z);
  initial begin
    #1 w = 8'd1;
    #20 $display("%0d %0d %0d %0d", w, x, y, z);
  end
endmodule
)";
    // No fused comb unit is emitted: a `.fN` symbol exists only for a group of
    // N > 1.
    CHECK(count_substr(emit(src), ".f3.entry(ptr %wake") == 0);
    CHECK(count_substr(emit(src, { .thunk = false }), ".f3(ptr %state") == 0);

    // And the loop still settles, identically under every lowering — excluding
    // the pair from fusion must not cost the fixpoint.
    check_all_lowerings(src, "1 5 5 5\n");
}

// LRM 9.2.2.2 (and 9.2.2.3 for always_latch): an always_comb "is automatically
// triggered once at time zero, after all initial and always procedures have been
// started". The time-zero run used to be queued in source order with everything else,
// so a comb written above an `initial` ran first. A disable of a block that has not
// been started is a no-op (9.6.2), so `disable blk` ran before `blk` existed and the
// block went on to print. Oracle: iverilog 13, which runs it last.
TEST_CASE("always_comb and always_latch run once at time zero after every initial has started") {
    SUBCASE("disable of a block of a later initial, always_comb") {
        check_all_lowerings(R"(
            module t;
                always_comb disable blk;
                initial begin : blk
                    #1 $display("FAILED: blk not disabled");
                end
                initial #2 $display("done");
            endmodule)",
                            "done\n");
    }
    SUBCASE("disable of a block of a later initial, always_latch") {
        check_all_lowerings(R"(
            module t;
                always_latch disable blk;
                initial begin : blk
                    #1 $display("FAILED: blk not disabled");
                end
                initial #2 $display("done");
            endmodule)",
                            "done\n");
    }
    SUBCASE("source order does not matter, in either direction") {
        const std::string comb_first = R"(
            module t;
                logic y;
                always_comb y = 1'b0;
                initial $display("y=%b", y);
            endmodule)";
        const std::string comb_last  = R"(
            module t;
                logic y;
                initial $display("y=%b", y);
                always_comb y = 1'b0;
            endmodule)";
        check_all_lowerings(comb_first, "y=x\n");
        check_all_lowerings(comb_last, "y=x\n");
    }
    // The seed numbers its groups by SCHEDULE group, and instances of one unit whose
    // clocked always wait on the very same signal (`t.clk`) share one. Those merged
    // rows shift every later number down, so the seed once asked "does this start late"
    // of a different fusion group than the one it was seeding, and an always_comb that
    // sat behind such instances ran in source order, before the initial it disables.
    SUBCASE("behind instances that share a schedule group, always_comb") {
        check_all_lowerings(R"(
            module ff;
                logic q = 0;
                always @(posedge t.clk) q <= ~q;
            endmodule
            module late;
                always_comb disable blk;
                initial begin : blk
                    #1 $display("FAILED: blk not disabled");
                end
            endmodule
            module t;
                logic clk = 0;
                ff u0();
                ff u1();
                ff u2();
                late l();
                initial #2 $display("done");
            endmodule)",
                            "done\n");
    }
    SUBCASE("behind instances that share a schedule group, always_latch") {
        check_all_lowerings(R"(
            module ff;
                logic q = 0;
                always @(posedge t.clk) q <= ~q;
            endmodule
            module late;
                always_latch disable blk;
                initial begin : blk
                    #1 $display("FAILED: blk not disabled");
                end
            endmodule
            module t;
                logic clk = 0;
                ff u0();
                ff u1();
                ff u2();
                late l();
                initial #2 $display("done");
            endmodule)",
                            "done\n");
    }
}

// Deferring an always_comb's time-zero run (above) must not cost the fusion of an
// assign / always_comb cone: a fused group is one body, deferred as a whole, which 4.9.1
// and 4.7 allow for the continuous assignments in it. Splitting the cone for the whole
// run made a mixed design 1.9x slower. The cone is `a -> b -> c -> d -> e` with the
// source `a` written by an initial: all four of b, c, d and e, two assigns and two
// procedures, are the instance's one comb group.
TEST_CASE("an assign and always_comb cone still fuses, and starts after the initials") {
    constexpr std::string_view src = R"(
        module t;
            logic [7:0] a = 0, b, c, d, e;
            assign b = a + 8'd1;
            always_comb c = b ^ 8'h5a;
            assign d = c + b;
            always_comb e = d - 8'd1;
            initial begin
                #1 a = 8'd9;
                #1 $display("%0d %0d %0d %0d", b, c, d, e);
            end
        endmodule
    )";
    CHECK(count_substr(emit(src), ".f4.entry(ptr %wake") == 1);
    check_all_lowerings(src, "10 80 90 89\n");
}

// Every comb-eligible process of an instance is one group, whether or not the
// processes depend on each other: two independent cones off two initials are one
// group of four, ordered producer before consumer within it.
TEST_CASE("comb fusion: independent cones of one instance are one group") {
    constexpr std::string_view src = R"(
        module t;
            logic [7:0] a = 0, b, c, a2 = 0, b2, c2;
            assign b  = a + 8'd1;
            assign c  = b + 8'd1;
            assign b2 = a2 + 8'd2;
            assign c2 = b2 + 8'd2;
            initial begin
                #1 a = 8'd9;
                #1 $display("%0d %0d %0d %0d", b, c, b2, c2);
                #1 a2 = 8'd20;
                #1 $display("%0d %0d %0d %0d", b, c, b2, c2);
            end
        endmodule
    )";
    CHECK(count_substr(emit(src), ".f4.entry(ptr %wake") == 1);
    check_all_lowerings(src, "10 11 2 4\n10 11 22 24\n");
}

// A unit's comb logic splits into segments by the inputs it depends on
// (docs/design/comb-logic.md): x and the port copy feeding the
// child read only the instance's own variable, z and w depend on the child's
// output y, so the parent has two groups of two rather than one of four, and the
// child can run between them. Values from iverilog 13.
TEST_CASE("comb fusion: logic behind a child's output is a segment of its own") {
    constexpr std::string_view src = R"(
        module alu(input logic [7:0] x, output logic [7:0] y);
            assign y = x + 8'd3;
        endmodule
        module t;
            logic [7:0] r = 0;
            logic [7:0] x, y, z, w;
            assign x = r * 8'd2;
            alu u(.x(x), .y(y));
            assign z = y ^ r;
            assign w = z + x;
            initial begin
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
                r = 8'd5;
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
                r = 8'd100;
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
            end
        endmodule
    )";
    const std::string ir = emit(src);
    CHECK(count_substr(ir, ".f2.entry(ptr %wake") == 2);
    CHECK(count_substr(ir, ".f4.entry(ptr %wake") == 0);
    check_all_lowerings(src, "0 3 3 3\n10 13 8 18\n200 203 175 119\n");
}

// A net that only its own comb group names lives in an alloca, with no slot in the
// instance's state, unless the design keeps every declared signal (`as_written`).
// The observable behavior is the same either way.
TEST_CASE("comb fusion: a net local to its group behaves as a stored one") {
    constexpr std::string_view src = R"(
        module t;
            logic [7:0] a = 0, s1, s2, y;
            assign s1 = a + 8'd1;
            assign s2 = s1 + 8'd2;
            assign y  = s2 + s1;
            initial begin
                #1 a = 8'h10;
                #1 $display("%h", y);
                #1 a = 8'h20;
                #1 $display("%h", y);
            end
        endmodule
    )";
    check_all_lowerings(src, "24\n44\n");
    CHECK(run_capture(src, { .as_written = true }) == "24\n44\n");
}

// A consumer fed from inside its own group still settles: s2's store is what s3
// and s4 read in the same activation.
constexpr const char* kChain = R"(
module top;
  reg  [7:0] a = 0;
  wire [7:0] s1, s2, s3, s4;
  assign s1 = a + 1;
  assign s2 = s1 + 2;
  assign s3 = s1 ^ s2;
  assign s4 = s3 + 3;
  initial begin
    #1 a = 8'h10;
    #1 $display("%h %h %h %h", s1, s2, s3, s4);
    #1 a = 8'h20;
    #1 $display("%h %h %h %h", s1, s2, s3, s4);
  end
endmodule
)";

TEST_CASE("comb fusion: a consumer fed from inside its own group still settles") {
    check_all_lowerings(kChain, "11 13 02 05\n21 23 02 05\n");
}

TEST_CASE("comb fusion: a branch whose input did not change keeps its value") {
    // Two independent branches off one shared producer. Touching x0 must leave
    // c1's value alone and still produce the right one.
    static const char* src = R"(
module top;
  reg  [7:0] x0 = 1, x1 = 2, s = 7;
  wire [7:0] sc, y0, y1, c0, c1;
  assign sc = s + 1;
  assign y0 = x0 + 1;
  assign y1 = x1 + 1;
  assign c0 = sc ^ y0;
  assign c1 = sc ^ y1;
  initial begin
    #1 $display("%h %h", c0, c1);
    x0 = 8'h10; #1 $display("%h %h", c0, c1);
    x1 = 8'h20; #1 $display("%h %h", c0, c1);
    s  = 8'h30; #1 $display("%h %h", c0, c1);
  end
endmodule
)";
    check_all_lowerings(src, "0a 0b\n19 0b\n19 29\n20 10\n");
}

TEST_CASE("comb fusion: a signal stored twice in one instant settles on the final value") {
    // Two stores to `a` with no delay between: the second wake finds the group
    // already queued and must not lose the chain's final value.
    static const char* src = R"(
module top;
  reg  [7:0] a = 0;
  wire [7:0] s1, s2, s3, s4;
  assign s1 = a + 1;
  assign s2 = s1 + 2;
  assign s3 = s1 ^ s2;
  assign s4 = s3 + 3;
  initial begin
    a = 8'h10;
    a = 8'h20;
    #1 $display("%h %h %h %h", s1, s2, s3, s4);
  end
endmodule
)";
    check_all_lowerings(src, "21 23 02 05\n");
}

TEST_CASE("comb fusion: a component of 141 members is correct") {
    // One group however many members the instance has: there is no cap and no split.
    std::string src = "module top;\n  reg [7:0] a = 0;\n  wire [7:0] hub;\n  assign hub = a + 1;\n";
    for (int i = 0; i < 70; ++i) {
        src += "  wire [7:0] p" + std::to_string(i) + ", q" + std::to_string(i) + ";\n";
    }
    for (int i = 0; i < 70; ++i) {
        src += "  assign p" + std::to_string(i) + " = hub + 8'd" + std::to_string(i) + ";\n";
        src += "  assign q" + std::to_string(i) + " = p" + std::to_string(i) + " ^ 8'h5a;\n";
    }
    src += "  initial begin\n    #1 a = 8'h10;\n    #1 $display(\"%h %h %h %h\", p0, q0, p69, q69);\n  end\nendmodule\n";
    check_all_lowerings(src, "11 4b 56 0c\n");
}

TEST_CASE("comb fusion: a group runs on an event it is sensitive to") {
    // `-> ev` wakes through the event object's waiter list, with no (signal, edge)
    // to name. The process sensitive to the event must still run.
    static const char* src = R"(
module top;
  event ev;
  reg  [7:0] a = 0;
  reg  [7:0] seen = 0;
  wire [7:0] s1, s2;
  assign s1 = a + 1;
  assign s2 = s1 + 2;
  always @(ev) seen = s2;
  initial begin
    #1 a = 8'h10;
    #1 -> ev;
    #1 $display("%h %h %h", s1, s2, seen);
  end
endmodule
)";
    check_all_lowerings(src, "11 13 13\n");
}

TEST_CASE("comb fusion: a process woken by two of its signals in one instant runs once") {
    static const char* src = R"(
module top;
  reg  [7:0] a = 0, b = 0;
  wire [7:0] s1, s2;
  integer runs = 0;
  assign s1 = a + b;
  assign s2 = s1 + 1;
  always @(a or b) runs = runs + 1;
  initial begin
    #1 runs = 0;
    a = 1; b = 1;      // both change in one instant: one activation
    #1 $display("%0d %h %h", runs, s1, s2);
  end
endmodule
)";
    check_all_lowerings(src, "1 02 03\n");
}

TEST_CASE("comb fusion: twin instances each keep their own group state") {
    // Two instances of one block, one group each, whose code is shared. Each
    // instance's group must read and write that instance's own signals.
    static const char* src = R"(
module leaf(input [7:0] id);
  reg  [7:0] a = 0;
  wire [7:0] s1, s2, s3, s4;
  assign s1 = a + 1;
  assign s2 = s1 + 2;
  assign s3 = s1 ^ s2;
  assign s4 = s3 + 3;
  initial begin
    #1 a = 8'h0e + id;
    #1 $display("leaf%0d %h %h %h %h", id, s1, s2, s3, s4);
    #1 a = 8'h11 + id;
    #1 $display("leaf%0d %h %h %h %h", id, s1, s2, s3, s4);
  end
endmodule
module top;
  leaf u0(8'd0);
  leaf u1(8'd1);
endmodule
)";
    check_all_lowerings(src, "leaf0 0f 11 1e 21\nleaf1 10 12 02 05\nleaf0 12 14 06 09\nleaf1 13 15 06 09\n");
}

TEST_CASE("comb fusion: a write from another instance reaches a group") {
    // top writes the twins' `a` by hierarchical reference, so the wake of s1's
    // process comes from code that is not the owner's.
    static const char* src = R"(
module leaf;
  reg  [7:0] a = 0;
  wire [7:0] s1, s2, s3, s4;
  assign s1 = a + 1;
  assign s2 = s1 + 2;
  assign s3 = s1 ^ s2;
  assign s4 = s3 + 3;
endmodule
module top;
  leaf u0();
  leaf u1();
  initial begin
    #1 u0.a = 8'h0e;
    #1 u1.a = 8'h11;
    #1 $display("%h %h", u0.s4, u1.s4);
    #1 u0.a = 8'h15; u1.a = 8'h0e;
    #1 $display("%h %h", u0.s4, u1.s4);
  end
endmodule
)";
    check_all_lowerings(src, "21 09\n11 21\n");
}

// A member a group runs although its own trigger did not fire must not make an
// event (B52): a body that stores one signal twice would change it and revert it.
// Written from the LRM by an author with no knowledge of the implementation,
// 2026-12-03, each checked against Icarus Verilog 13, which agrees on every one.

TEST_CASE("comb fusion: gated member, baseline") {
    // An upstream input changes but its output does not, so the downstream procedure that writes its output twice
    // must not run: posedge, negedge and @(y) counters stay put. LRM 4.3, 4.5, 4.9.3, 6.8, 9.4, 9.4.2, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 1, c = 1;
  logic t, y;
  int pos = 0, neg = 0, ev = 0;
  always @* t = a | (b & c);
  always @* begin : p2
    y = 0;
    if (t & b) y = 1;
  end
  always @(posedge y) pos = pos + 1;
  always @(negedge y) neg = neg + 1;
  always @(y) ev = ev + 1;
  task show(input string s);
    $display("%s t=%0d y=%0d pos=%0d neg=%0d ev=%0d", s, t, y, pos, neg, ev);
  endtask
  initial begin
    #1 c = 0; #1 show("c=0");
    c = 1;    #1 show("c=1");
    a = 1;    #1 show("a=1");
    a = 0;    #1 show("a=0");
    c = 0;    #1 show("c=0");
    a = 1;    #1 show("a=1");
    c = 1;    #1 show("c=1");
    $finish;
  end
endmodule
)sv",
                       R"sv(c=0 t=0 y=0 pos=0 neg=1 ev=1
c=1 t=1 y=1 pos=1 neg=1 ev=2
a=1 t=1 y=1 pos=1 neg=1 ev=2
a=0 t=1 y=1 pos=1 neg=1 ev=2
c=0 t=0 y=0 pos=1 neg=2 ev=3
a=1 t=1 y=1 pos=2 neg=2 ev=4
c=1 t=1 y=1 pos=2 neg=2 ev=4
)sv");
}

TEST_CASE("comb fusion: gated member, direct read") {
    // The double-writing procedure also reads the changed input, so it runs, and its glitch adds one posedge and
    // one negedge. LRM 4.3, 4.5, 4.7, 4.9.3, 9.4.2, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 1, c = 1;
  logic t, y;
  int pos = 0, neg = 0, ev = 0, ev0;
  always @* t = a | (b & c);
  always @* begin : p2
    y = 0;
    if (t & (b | a)) y = 1;
  end
  always @(posedge y) pos = pos + 1;
  always @(negedge y) neg = neg + 1;
  always @(y) ev = ev + 1;
  task show(input string s, input int lo, input int hi);
    $display("%s t=%0d y=%0d pos=%0d neg=%0d ev_step_in_%0d_%0d=%0d", s, t, y, pos, neg, lo, hi,
             ev - ev0 >= lo && ev - ev0 <= hi);
  endtask
  initial begin
    #1 ev0 = ev; c = 0; #1 show("c=0", 1, 1);
    ev0 = ev; c = 1;    #1 show("c=1", 1, 1);
    ev0 = ev; a = 1;    #1 show("a=1", 1, 2);
    ev0 = ev; a = 0;    #1 show("a=0", 1, 2);
    ev0 = ev; a = 1;    #1 show("a=1", 1, 2);
    ev0 = ev; c = 0;    #1 show("c=0", 0, 0);
    $finish;
  end
endmodule
)sv",
                       R"sv(c=0 t=0 y=0 pos=0 neg=1 ev_step_in_1_1=1
c=1 t=1 y=1 pos=1 neg=1 ev_step_in_1_1=1
a=1 t=1 y=1 pos=2 neg=2 ev_step_in_1_2=1
a=0 t=1 y=1 pos=3 neg=3 ev_step_in_1_2=1
a=1 t=1 y=1 pos=4 neg=4 ev_step_in_1_2=1
c=0 t=1 y=1 pos=4 neg=4 ev_step_in_0_0=1
)sv");
}

TEST_CASE("comb fusion: gated member, chain3") {
    // Three stages: the middle one runs but its output does not change, so the last, double-writing one must not
    // run. LRM 4.3, 4.5, 9.4.2, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 1, c = 0;
  logic t1, t2, y;
  int n2 = 0, e1 = 0, pos = 0, neg = 0, ev = 0;
  always @* t1 = a ^ b;
  always @* begin : s2
    t2 = t1 | c;
    n2 = n2 + 1;
  end
  always @* begin : s3
    y = 0;
    if (t2) y = 1;
  end
  always @(t1) e1 = e1 + 1;
  always @(posedge y) pos = pos + 1;
  always @(negedge y) neg = neg + 1;
  always @(y) ev = ev + 1;
  task show(input string s);
    $display("%s t1=%0d t2=%0d y=%0d n2=%0d e1=%0d pos=%0d neg=%0d ev=%0d",
             s, t1, t2, y, n2, e1, pos, neg, ev);
  endtask
  initial begin
    #1 b = 0; #1 show("b=0");
    c = 1;    #1 show("c=1");
    a = 1;    #1 show("a=1");
    b = 1;    #1 show("b=1");
    a = 0;    #1 show("a=0");
    $finish;
  end
endmodule
)sv",
                       R"sv(b=0 t1=0 t2=0 y=0 n2=1 e1=1 pos=0 neg=1 ev=1
c=1 t1=0 t2=1 y=1 n2=2 e1=1 pos=1 neg=1 ev=2
a=1 t1=1 t2=1 y=1 n2=3 e1=2 pos=1 neg=1 ev=2
b=1 t1=0 t2=1 y=1 n2=4 e1=3 pos=1 neg=1 ev=2
a=0 t1=1 t2=1 y=1 n2=5 e1=4 pos=1 neg=1 ev=2
)sv");
}

TEST_CASE("comb fusion: gated member, fanout") {
    // One producer with two readers: only the reader whose input changed runs. LRM 4.3, 4.5, 9.4.2, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 0;
  logic t, u, y1, y2;
  int r1 = 0, r2 = 0, pos1 = 0, neg1 = 0, pos2 = 0, neg2 = 0;
  always @* begin : prod
    t = a | b;
    u = a & b;
  end
  always @* begin : d1
    r1 = r1 + 1;
    y1 = 0;
    if (t) y1 = 1;
  end
  always @* begin : d2
    r2 = r2 + 1;
    y2 = 1;
    if (!u) y2 = 0;
  end
  always @(posedge y1) pos1 = pos1 + 1;
  always @(negedge y1) neg1 = neg1 + 1;
  always @(posedge y2) pos2 = pos2 + 1;
  always @(negedge y2) neg2 = neg2 + 1;
  task show(input string s);
    $display("%s t=%0d u=%0d y1=%0d y2=%0d r1=%0d r2=%0d pos1=%0d neg1=%0d pos2=%0d neg2=%0d",
             s, t, u, y1, y2, r1, r2, pos1, neg1, pos2, neg2);
  endtask
  initial begin
    #1 a = 1; #1 show("a=1");
    b = 1;    #1 show("b=1");
    a = 0;    #1 show("a=0");
    b = 0;    #1 show("b=0");
    b = 1;    #1 show("b=1");
    $finish;
  end
endmodule
)sv",
                       R"sv(a=1 t=1 u=0 y1=1 y2=0 r1=1 r2=1 pos1=1 neg1=1 pos2=1 neg2=1
b=1 t=1 u=1 y1=1 y2=1 r1=1 r2=2 pos1=1 neg1=1 pos2=2 neg2=1
a=0 t=1 u=0 y1=1 y2=0 r1=1 r2=3 pos1=1 neg1=1 pos2=2 neg2=2
b=0 t=0 u=0 y1=0 y2=0 r1=2 r2=3 pos1=1 neg1=2 pos2=2 neg2=2
b=1 t=1 u=0 y1=1 y2=0 r1=3 r2=3 pos1=2 neg1=2 pos2=2 neg2=2
)sv");
}

TEST_CASE("comb fusion: gated member, glitch in") {
    // An input set to 1 and back to 0 within another procedure's single run still wakes the reader. LRM 4.3, 4.5,
    // 4.7, 4.9.3, 9.4.2, 9.4.2.1, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic s = 0, k = 0, g = 0;
  logic y;
  int np = 0, nd = 0, pos = 0, neg = 0, nd0, pos0, neg0;
  always @(s) begin : P
    g = 1;
    g = 0;
    np = np + 1;
  end
  always @* begin : D
    nd = nd + 1;
    y = 0;
    if (g | k) y = 1;
  end
  always @(posedge y) pos = pos + 1;
  always @(negedge y) neg = neg + 1;
  task snap; nd0 = nd; pos0 = pos; neg0 = neg; endtask
  task glitchstep(input string st);
    $display("%s g=%0d y=%0d np=%0d D_step_in_1_2=%0d edges_eq_D_step=%0d", st, g, y, np,
             nd - nd0 >= 1 && nd - nd0 <= 2, pos - pos0 == nd - nd0 && neg - neg0 == nd - nd0);
  endtask
  initial begin
    #1 k = 1;
    #1 $display("k=1 g=%0d y=%0d np=%0d nd=%0d pos=%0d neg=%0d", g, y, np, nd, pos, neg);
    snap; s = 1; #1 glitchstep("s=1");
    snap; s = 0; #1 glitchstep("s=0");
    snap; k = 0;
    #1 $display("k=0 g=%0d y=%0d np=%0d D_step=%0d pos_step=%0d neg_step=%0d", g, y, np,
                nd - nd0, pos - pos0, neg - neg0);
    $finish;
  end
endmodule
)sv",
                       R"sv(k=1 g=0 y=1 np=0 nd=1 pos=1 neg=1
s=1 g=0 y=1 np=1 D_step_in_1_2=1 edges_eq_D_step=1
s=0 g=0 y=1 np=2 D_step_in_1_2=1 edges_eq_D_step=1
k=0 g=0 y=0 np=2 D_step=1 pos_step=0 neg_step=1
)sv");
}

TEST_CASE("comb fusion: gated member, vector") {
    // A vector reset to 0 then rebuilt, watched by @(out) and by posedge and negedge on the whole vector. LRM 4.3,
    // 4.5, 4.7, 9.4.2, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic [3:0] x = 4'b0000;
  logic [3:0] w, out;
  int pos = 0, neg = 0, ev = 0, ev0;
  always @* w = x & 4'b0111;
  always @* begin : p2
    out = 4'b0000;
    out = {w[2:0], w[0] | w[1]};
  end
  always @(posedge out) pos = pos + 1;
  always @(negedge out) neg = neg + 1;
  always @(out) ev = ev + 1;
  task show(input int lo, input int hi);
    $display("x=%b w=%b out=%b pos=%0d neg=%0d ev_step_in_%0d_%0d=%0d", x, w, out, pos, neg,
             lo, hi, ev - ev0 >= lo && ev - ev0 <= hi);
  endtask
  initial begin
    #1 ev0 = ev; x = 4'b1000; #1 show(1, 1);
    ev0 = ev; x = 4'b1001;    #1 show(1, 1);
    ev0 = ev; x = 4'b0001;    #1 show(0, 0);
    ev0 = ev; x = 4'b0011;    #1 show(1, 2);
    ev0 = ev; x = 4'b1011;    #1 show(0, 0);
    ev0 = ev; x = 4'b0010;    #1 show(1, 2);
    ev0 = ev; x = 4'b1010;    #1 show(0, 0);
    $finish;
  end
endmodule
)sv",
                       R"sv(x=1000 w=0000 out=0000 pos=0 neg=1 ev_step_in_1_1=1
x=1001 w=0001 out=0011 pos=1 neg=1 ev_step_in_1_1=1
x=0001 w=0001 out=0011 pos=1 neg=1 ev_step_in_0_0=1
x=0011 w=0011 out=0111 pos=2 neg=2 ev_step_in_1_2=1
x=1011 w=0011 out=0111 pos=2 neg=2 ev_step_in_0_0=1
x=0010 w=0010 out=0101 pos=3 neg=3 ev_step_in_1_2=1
x=1010 w=0010 out=0101 pos=3 neg=3 ev_step_in_0_0=1
)sv");
}

TEST_CASE("comb fusion: gated member, bitloop") {
    // A loop writing each bit once: @(v) counts once per change. LRM 4.3, 4.5, 6.8, 9.4.2, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic [3:0] x = 4'b0000, w = 4'b0000, v = 4'b0000;
  int r = 0, ev = 0;
  always @* w = x & 4'b0111;
  always @* begin : p2
    r = r + 1;
    for (int i = 0; i < 4; i++) v[i] = w[3 - i];
  end
  always @(v) ev = ev + 1;
  task show;
    $display("x=%b w=%b v=%b r=%0d ev=%0d", x, w, v, r, ev);
  endtask
  initial begin
    #1 x = 4'b0001; #1 show;
    x = 4'b1001;    #1 show;
    x = 4'b0011;    #1 show;
    x = 4'b1011;    #1 show;
    x = 4'b0010;    #1 show;
    x = 4'b1010;    #1 show;
    $finish;
  end
endmodule
)sv",
                       R"sv(x=0001 w=0001 v=1000 r=1 ev=1
x=1001 w=0001 v=1000 r=1 ev=1
x=0011 w=0011 v=1100 r=2 ev=2
x=1011 w=0011 v=1100 r=2 ev=2
x=0010 w=0010 v=0100 r=3 ev=3
x=1010 w=0010 v=0100 r=3 ev=3
)sv");
}

TEST_CASE("comb fusion: gated member, accum") {
    // An accumulator reset then rebuilt, with its upstream unchanged and changed. LRM 4.3, 4.5, 4.7, 6.8, 9.4.2,
    // 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic [3:0] x = 4'b0011, m = 4'b0001, w = 4'b0001;
  int acc = 1, r = 0, ev = 0, ev0;
  always @* w = x & m;
  always @* begin : p2
    r = r + 1;
    acc = 0;
    for (int i = 0; i < 4; i++) acc = acc + w[i];
  end
  always @(acc) ev = ev + 1;
  task show(input string s, input int lo, input int hi);
    $display("%s w=%b acc=%0d r=%0d ev_step_in_%0d_%0d=%0d", s, w, acc, r, lo, hi,
             ev - ev0 >= lo && ev - ev0 <= hi);
  endtask
  initial begin
    #1 ev0 = ev; m = 4'b0101; #1 show("m=0101", 0, 0);
    ev0 = ev; m = 4'b0111;    #1 show("m=0111", 1, 3);
    ev0 = ev; x = 4'b1011;    #1 show("x=1011", 0, 0);
    ev0 = ev; m = 4'b1111;    #1 show("m=1111", 1, 4);
    ev0 = ev; x = 4'b0000;    #1 show("x=0000", 1, 1);
    ev0 = ev; x = 4'b0100;    #1 show("x=0100", 1, 1);
    ev0 = ev; m = 4'b0111;    #1 show("m=0111", 0, 0);
    $finish;
  end
endmodule
)sv",
                       R"sv(m=0101 w=0001 acc=1 r=0 ev_step_in_0_0=1
m=0111 w=0011 acc=2 r=1 ev_step_in_1_3=1
x=1011 w=0011 acc=2 r=1 ev_step_in_0_0=1
m=1111 w=1011 acc=3 r=2 ev_step_in_1_4=1
x=0000 w=0000 acc=0 r=3 ev_step_in_1_1=1
x=0100 w=0100 acc=1 r=4 ev_step_in_1_1=1
m=0111 w=0100 acc=1 r=4 ev_step_in_0_0=1
)sv");
}

TEST_CASE("comb fusion: gated member, explicit") {
    // Explicit sensitivity lists, including a listed variable the body never reads. LRM 4.3, 4.5, 6.8, 9.4.2,
    // 9.4.2.1.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 1, c = 1, t = 1, y = 1, z = 1;
  int py = 0, ny = 0, ey = 0, pz = 0, nz = 0;
  always @(a or b or c) t = a | (b & c);
  always @(t, b) begin : p2
    y = 0;
    if (t & b) y = 1;
  end
  always @(t or a) begin : p3
    z = 0;
    if (t) z = 1;
  end
  always @(posedge y) py = py + 1;
  always @(negedge y) ny = ny + 1;
  always @(y) ey = ey + 1;
  always @(posedge z) pz = pz + 1;
  always @(negedge z) nz = nz + 1;
  task show(input string s);
    $display("%s t=%0d y=%0d z=%0d py=%0d ny=%0d ey=%0d pz=%0d nz=%0d", s, t, y, z, py, ny, ey, pz, nz);
  endtask
  initial begin
    #1 a = 1; #1 show("a=1");
    c = 0;    #1 show("c=0");
    b = 0;    #1 show("b=0");
    b = 1;    #1 show("b=1");
    c = 1;    #1 show("c=1");
    $finish;
  end
endmodule
)sv",
                       R"sv(a=1 t=1 y=1 z=1 py=0 ny=0 ey=0 pz=1 nz=1
c=0 t=1 y=1 z=1 py=0 ny=0 ey=0 pz=1 nz=1
b=0 t=1 y=0 z=1 py=0 ny=1 ey=1 pz=1 nz=1
b=1 t=1 y=1 z=1 py=1 ny=1 ey=2 pz=1 nz=1
c=1 t=1 y=1 z=1 py=1 ny=1 ey=2 pz=1 nz=1
)sv");
}

TEST_CASE("comb fusion: gated member, assign") {
    // The producer is a continuous assignment. LRM 4.3, 4.9.1, 9.4.2, 9.4.2.2, 10.3.2, 12.4.
    check_with_unfused(R"sv(
module top;
  logic a, b, c;
  logic t, y;
  int pos = 0, neg = 0, ev = 0;
  assign t = a | (b & c);
  always @* begin : p2
    y = 0;
    if (t & b) y = 1;
  end
  always @(posedge y) pos = pos + 1;
  always @(negedge y) neg = neg + 1;
  always @(y) ev = ev + 1;
  task show(input string s);
    $display("%s t=%0d y=%0d pos=%0d neg=%0d ev=%0d", s, t, y, pos, neg, ev);
  endtask
  initial begin
    #1 b = 1; #1 show("b=1");
    c = 1;    #1 show("c=1");
    a = 1;    #1 show("a=1");
    a = 0;    #1 show("a=0");
    c = 0;    #1 show("c=0");
    a = 1;    #1 show("a=1");
    c = 1;    #1 show("c=1");
    $finish;
  end
endmodule
)sv",
                       R"sv(b=1 t=x y=0 pos=0 neg=1 ev=1
c=1 t=1 y=1 pos=1 neg=1 ev=2
a=1 t=1 y=1 pos=1 neg=1 ev=2
a=0 t=1 y=1 pos=1 neg=1 ev=2
c=0 t=0 y=0 pos=1 neg=2 ev=3
a=1 t=1 y=1 pos=2 neg=2 ev=4
c=1 t=1 y=1 pos=2 neg=2 ev=4
)sv");
}

TEST_CASE("comb fusion: gated member, instances") {
    // Three instances of one module: only the instance whose input changed runs. LRM 4.3, 4.5, 6.8, 9.4.2, 9.4.2.2,
    // 23.6.
    check_with_unfused(
      R"sv(
module pat;
  logic a = 0, b = 1, c = 1, t = 1, y = 1;
  int r = 0, pos = 0, neg = 0, ev = 0;
  always @* t = a | (b & c);
  always @* begin : p2
    r = r + 1;
    y = 0;
    if (t & b) y = 1;
  end
  always @(posedge y) pos = pos + 1;
  always @(negedge y) neg = neg + 1;
  always @(y) ev = ev + 1;
endmodule

module top;
  pat u0(), u1(), u2();
  task show(input string s);
    $display("%s | u0 y=%0d r=%0d pos=%0d neg=%0d ev=%0d | u1 y=%0d r=%0d pos=%0d neg=%0d ev=%0d | u2 y=%0d r=%0d pos=%0d neg=%0d ev=%0d",
             s, u0.y, u0.r, u0.pos, u0.neg, u0.ev, u1.y, u1.r, u1.pos, u1.neg, u1.ev,
             u2.y, u2.r, u2.pos, u2.neg, u2.ev);
  endtask
  initial begin
    #1 u1.a = 1; #1 show("u1.a=1");
    u0.c = 0;    #1 show("u0.c=0");
    u1.c = 0;    #1 show("u1.c=0");
    u0.a = 1;    #1 show("u0.a=1");
    u2.a = 1;    #1 show("u2.a=1");
    u1.a = 0;    #1 show("u1.a=0");
    $finish;
  end
endmodule
)sv",
      R"sv(u1.a=1 | u0 y=1 r=0 pos=0 neg=0 ev=0 | u1 y=1 r=0 pos=0 neg=0 ev=0 | u2 y=1 r=0 pos=0 neg=0 ev=0
u0.c=0 | u0 y=0 r=1 pos=0 neg=1 ev=1 | u1 y=1 r=0 pos=0 neg=0 ev=0 | u2 y=1 r=0 pos=0 neg=0 ev=0
u1.c=0 | u0 y=0 r=1 pos=0 neg=1 ev=1 | u1 y=1 r=0 pos=0 neg=0 ev=0 | u2 y=1 r=0 pos=0 neg=0 ev=0
u0.a=1 | u0 y=1 r=2 pos=1 neg=1 ev=2 | u1 y=1 r=0 pos=0 neg=0 ev=0 | u2 y=1 r=0 pos=0 neg=0 ev=0
u2.a=1 | u0 y=1 r=2 pos=1 neg=1 ev=2 | u1 y=1 r=0 pos=0 neg=0 ev=0 | u2 y=1 r=0 pos=0 neg=0 ev=0
u1.a=0 | u0 y=1 r=2 pos=1 neg=1 ev=2 | u1 y=0 r=1 pos=0 neg=1 ev=1 | u2 y=1 r=0 pos=0 neg=0 ev=0
)sv");
}

TEST_CASE("comb fusion: gated member, reader runs") {
    // A downstream procedure counts its runs in a static variable of its named block. LRM 4.3, 4.5, 6.8, 6.21,
    // 9.4.2, 9.4.2.2, 23.6.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 1, c = 1, t = 1, y = 1, z = 0;
  always @* t = a | (b & c);
  always @* begin : p2
    y = 0;
    if (t & b) y = 1;
  end
  always @* begin : q
    static int runs = 0;
    runs = runs + 1;
    z = ~y;
  end
  task show(input string s);
    $display("%s t=%0d y=%0d z=%0d q.runs=%0d", s, t, y, z, top.q.runs);
  endtask
  initial begin
    #1 a = 1; #1 show("a=1");
    c = 0;    #1 show("c=0");
    b = 0;    #1 show("b=0");
    b = 1;    #1 show("b=1");
    a = 0;    #1 show("a=0");
    c = 1;    #1 show("c=1");
    a = 1;    #1 show("a=1");
    $finish;
  end
endmodule
)sv",
                       R"sv(a=1 t=1 y=1 z=0 q.runs=0
c=0 t=1 y=1 z=0 q.runs=0
b=0 t=1 y=0 z=1 q.runs=1
b=1 t=1 y=1 z=0 q.runs=2
a=0 t=0 y=0 z=1 q.runs=3
c=1 t=1 y=1 z=0 q.runs=4
a=1 t=1 y=1 z=0 q.runs=4
)sv");
}

TEST_CASE("comb fusion: gated member, case default") {
    // A default store followed by a case arm. LRM 4.3, 4.5, 4.7, 9.4.2, 9.4.2.2.
    check_with_unfused(R"sv(
module top;
  logic [1:0] idx = 2'd0, s = 2'd0;
  logic mode = 0, en = 1;
  logic [3:0] oh = 4'b0001;
  int r = 0, pos = 0, neg = 0, ev = 0, ev0;
  always @* s = mode ? 2'd3 : idx;
  always @* begin : dec
    r = r + 1;
    oh = 4'b0000;
    case (s)
      2'd0: oh[0] = en;
      2'd1: oh[1] = en;
      2'd2: oh[2] = en;
      default: oh[3] = en;
    endcase
  end
  always @(posedge oh) pos = pos + 1;
  always @(negedge oh) neg = neg + 1;
  always @(oh) ev = ev + 1;
  task show(input string st, input int lo, input int hi);
    $display("%s s=%0d oh=%b r=%0d pos=%0d neg=%0d ev_step_in_%0d_%0d=%0d", st, s, oh, r, pos, neg,
             lo, hi, ev - ev0 >= lo && ev - ev0 <= hi);
  endtask
  initial begin
    #1 ev0 = ev; mode = 1; #1 show("mode=1", 1, 2);
    ev0 = ev; idx = 2'd1;  #1 show("idx=1", 0, 0);
    ev0 = ev; idx = 2'd2;  #1 show("idx=2", 0, 0);
    ev0 = ev; mode = 0;    #1 show("mode=0", 1, 2);
    ev0 = ev; idx = 2'd0;  #1 show("idx=0", 1, 2);
    ev0 = ev; mode = 1;    #1 show("mode=1", 1, 2);
    ev0 = ev; idx = 2'd1;  #1 show("idx=1", 0, 0);
    $finish;
  end
endmodule
)sv",
                       R"sv(mode=1 s=3 oh=1000 r=1 pos=0 neg=1 ev_step_in_1_2=1
idx=1 s=3 oh=1000 r=1 pos=0 neg=1 ev_step_in_0_0=1
idx=2 s=3 oh=1000 r=1 pos=0 neg=1 ev_step_in_0_0=1
mode=0 s=2 oh=0100 r=2 pos=0 neg=1 ev_step_in_1_2=1
idx=0 s=0 oh=0001 r=3 pos=1 neg=1 ev_step_in_1_2=1
mode=1 s=3 oh=1000 r=4 pos=1 neg=2 ev_step_in_1_2=1
idx=1 s=3 oh=1000 r=4 pos=1 neg=2 ev_step_in_0_0=1
)sv");
}

TEST_CASE("comb fusion: gated member, same value") {
    // The procedure is woken but rewrites the values its outputs hold, so nothing fires downstream. LRM 4.3, 6.21,
    // 9.4.2, 9.4.2.2, 10.4.1, 23.6.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 1, c = 1, t = 1, y = 1, z = 0;
  int pos = 0, neg = 0, ev = 0;
  always @* t = a | (b & c);
  always @* begin : p2
    static int runs = 0;
    runs = runs + 1;
    y = t & b;
    if (a | c) y = t & b;
  end
  always @* begin : q
    static int runs = 0;
    runs = runs + 1;
    z = ~y;
  end
  always @(posedge y) pos = pos + 1;
  always @(negedge y) neg = neg + 1;
  always @(y) ev = ev + 1;
  task show(input string s);
    $display("%s t=%0d y=%0d z=%0d p2.runs=%0d q.runs=%0d pos=%0d neg=%0d ev=%0d",
             s, t, y, z, top.p2.runs, top.q.runs, pos, neg, ev);
  endtask
  initial begin
    #1 a = 1; #1 show("a=1");
    c = 0;    #1 show("c=0");
    b = 0;    #1 show("b=0");
    b = 1;    #1 show("b=1");
    c = 1;    #1 show("c=1");
    $finish;
  end
endmodule
)sv",
                       R"sv(a=1 t=1 y=1 z=0 p2.runs=1 q.runs=0 pos=0 neg=0 ev=0
c=0 t=1 y=1 z=0 p2.runs=2 q.runs=0 pos=0 neg=0 ev=0
b=0 t=1 y=0 z=1 p2.runs=3 q.runs=1 pos=0 neg=1 ev=1
b=1 t=1 y=1 z=0 p2.runs=4 q.runs=2 pos=1 neg=1 ev=2
c=1 t=1 y=1 z=0 p2.runs=5 q.runs=2 pos=1 neg=1 ev=2
)sv");
}

TEST_CASE("comb fusion: gated member, reader glitch") {
    // A change of y that reverts within one run still wakes its reader. LRM 4.3, 4.5, 4.7, 6.21, 9.4.2, 9.4.2.2,
    // 23.6.
    check_with_unfused(R"sv(
module top;
  logic a = 0, b = 1, c = 1, t = 1, y = 1, z = 0;
  int q0;
  always @* t = a | (b & c);
  always @* begin : p2
    y = 0;
    if (t & (b | a)) y = 1;
  end
  always @* begin : q
    static int runs = 0;
    runs = runs + 1;
    z = ~y;
  end
  initial begin
    #1 c = 0;
    #1 $display("c=0 t=%0d y=%0d z=%0d q.runs=%0d", t, y, z, top.q.runs);
    c = 1;
    #1 $display("c=1 t=%0d y=%0d z=%0d q.runs=%0d", t, y, z, top.q.runs);
    q0 = top.q.runs; a = 1;
    #1 $display("a=1 t=%0d y=%0d q_step_in_1_2=%0d", t, y,
                top.q.runs - q0 >= 1 && top.q.runs - q0 <= 2);
    q0 = top.q.runs; c = 0;
    #1 $display("c=0 t=%0d y=%0d q_step=%0d", t, y, top.q.runs - q0);
    $finish;
  end
endmodule
)sv",
                       R"sv(c=0 t=0 y=0 z=1 q.runs=1
c=1 t=1 y=1 z=0 q.runs=2
a=1 t=1 y=1 q_step_in_1_2=1
c=0 t=1 y=1 q_step=0
)sv");
}

TEST_CASE("comb fusion: two instances hold an object beside wires only their own logic reads") {
    // LRM 10.3.2 and 23.3.2: each instance computes from its own wires, (d + 1) ^ 3 of the d
    // it samples; LRM 8.4: each handle names the object its instance made.
    const std::string out = run_capture(R"sv(
class C;
  int v;
endclass
module leaf(input logic clk, input logic [7:0] d, output logic [7:0] q);
  C h;
  logic [7:0] sum, mix;
  assign sum = d + 8'd1;
  assign mix = sum ^ 8'h3;
  always_ff @(posedge clk) q <= mix;
  initial begin
    h = new;
    #2 h.v = int'(d);
    #2 $display("%m %0d %0d", h.v, q);
  end
endmodule
module top;
  logic clk = 0;
  logic [7:0] p, q;
  leaf x(clk, 8'd3, p);
  leaf y(clk, 8'd4, q);
  initial #1 clk = 1;
endmodule
)sv");
    const bool in_order = out == "top.x 3 7\ntop.y 4 6\n" || out == "top.y 4 6\ntop.x 3 7\n";
    CHECK_MESSAGE(in_order, out);
}

// LRM 27.5, 23.10.4.1: parameter values select the generate block, and so the nets an instance
// declares. Each instance has an input of its own and a register that holds while the logic
// before it runs again.
TEST_CASE("comb fusion: instances that differ in how many wires only their own logic reads") {
    const std::string leaf = R"sv(
module leaf #(parameter bit LONG = 0) (input logic clk, input logic [7:0] a, output logic [7:0] y);
  logic [7:0] m, held;
  if (LONG) begin : g
    logic [7:0] t0, t1, t2;
    always_comb t0 = a ^ 8'h11;
    always_comb t1 = t0 + 8'd1;
    always_comb t2 = t1 ^ 8'h03;
    always_comb m = t2 + 8'd7;
  end else begin : g
    logic [7:0] t0;
    always_comb t0 = a ^ 8'h11;
    always_comb m = t0 + 8'd1;
  end
  always_ff @(posedge clk) held <= m;
  always_comb y = held;
endmodule
)sv";
    const auto top = [](const std::string& leaves) {
        return "module top;\n  logic clk = 0;\n  logic [7:0] as = 8'h20, al = 8'h40, s, l;\n" + leaves + R"sv(
  initial begin
    #1 clk = 1;
    #1 $display("%h %h", s, l);
    as = 8'h42; al = 8'h05;
    #1 $display("%h %h", s, l);
    clk = 0;
    #1 clk = 1;
    #1 $display("%h %h", s, l);
  end
endmodule
)sv";
    };
    const std::string wide = "  leaf #(1) u1(clk, al, l);\n", narrow = "  leaf #(0) u0(clk, as, s);\n";
    CHECK(run_capture(leaf + top(wide + narrow)) == "32 58\n32 58\n54 1d\n");
    CHECK(run_capture(leaf + top(narrow + wide)) == "32 58\n32 58\n54 1d\n");
}

// LRM 10.3.2, 8.4: the wires follow the handle, in each instance its own.
TEST_CASE("comb fusion: class handles that only an instance's own logic reads") {
    SUBCASE("beside other signals") {
        CHECK(run_capture(R"sv(
class C;
endclass
module leaf(input logic d, output logic y);
  C h, t, u;
  assign t = h;
  assign u = t;
  assign y = (u != null) ^ d;
endmodule
module top;
  wire y0, y1;
  logic d = 0;
  leaf a(d, y0);
  leaf b(d, y1);
  initial begin
    a.h = new;
    #1 $display("%b %b", y0, y1);
    a.h = null;
    b.h = new;
    #1 $display("%b %b", y0, y1);
  end
endmodule
)sv") == "1 0\n0 1\n");
    }
    SUBCASE("alone") {
        CHECK(run_capture(R"sv(
class C;
endclass
C g, r;
module leaf;
  C t;
  assign t = g;
  assign r = t;
endmodule
module top;
  leaf l();
  initial begin
    g = new;
    #1 $display("%0d", r == g);
  end
endmodule
)sv") == "1\n");
    }
}
