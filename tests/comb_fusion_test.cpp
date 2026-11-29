#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"
#include "ir/LlvmBackend.h"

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
// FUSION DECISION rather than on a settled value, deliberately: see
// docs/design/fork-join.md. A hidden edge that closes a cycle must keep the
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
// (docs/design/comb-fusion.md, "Eligibility and grouping"): x and the port copy feeding the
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
