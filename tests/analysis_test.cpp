#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "ir/Analysis.h"

using namespace clotho;

namespace {

struct Analyzed {
    LowerResult     lowered;
    ir::DesignFacts facts;

    const ir::Module& mod() const {
        return *lowered.module;
    }

    // Index of the signal whose (possibly hierarchical) name is `name` or ends
    // with ".name". Fails the test if no such signal exists.
    uint32_t sig(std::string_view name) const {
        const auto signals = mod().signals();
        for (size_t i = 0; i < signals.size(); ++i) {
            const std::string& n = signals[i].name;
            if (n == name || (n.size() > name.size() && n.compare(n.size() - name.size(), name.size(), name) == 0 &&
                              n[n.size() - name.size() - 1] == '.')) {
                return static_cast<uint32_t>(i);
            }
        }
        FAIL("no signal named ", name);
        return 0;
    }
};

// The facts of every process of the design as written (Lower.h, lower_text).
Analyzed run(std::string_view source) {
    Analyzed a{ .lowered = lower_text(source, nullptr, ir::SystemAccess::Off, false, /*as_written=*/true),
                .facts   = {} };
    REQUIRE_MESSAGE(a.lowered.ok, a.lowered.diagnostic_text());
    REQUIRE(a.lowered.module != nullptr);
    a.facts = ir::analyze(*a.lowered.module);

    return a;
}

} // namespace

// The two polarities are the load-bearing property of TagInfo: the purity
// whitelist must fail closed (a new op is NOT pure, so it cannot be fused) while
// the thunk blacklist fails open (a new op does not block elision). Getting these
// backwards would either silently disable fusion or silently mis-elide.
TEST_CASE("tag_info keeps the whitelist and blacklist polarities apart") {
    // Pure value ops are fusable and do not block thunk elision.
    for (const ir::Inst::Tag t :
         { ir::Inst::Tag::Add, ir::Inst::Tag::Band, ir::Inst::Tag::Select, ir::Inst::Tag::Cond }) {
        CHECK(ir::tag_info(t).pure);
        CHECK_FALSE(ir::tag_info(t).blocks_thunk);
    }
    // Suspension points and frame-resident RNG block elision and are not pure.
    for (const ir::Inst::Tag t : { ir::Inst::Tag::Delay,
                                   ir::Inst::Tag::Wait,
                                   ir::Inst::Tag::TaskCall,
                                   ir::Inst::Tag::Fork,
                                   ir::Inst::Tag::Urandom,
                                   ir::Inst::Tag::StrobePend }) {
        CHECK(ir::tag_info(t).blocks_thunk);
        CHECK_FALSE(ir::tag_info(t).pure);
    }
    // Effectful ops are neither: not fusable, but they do not stop elision.
    for (const ir::Inst::Tag t :
         { ir::Inst::Tag::Display, ir::Inst::Tag::Store, ir::Inst::Tag::StoreNb, ir::Inst::Tag::Call }) {
        CHECK_FALSE(ir::tag_info(t).pure);
        CHECK_FALSE(ir::tag_info(t).blocks_thunk);
    }
    // $random stays thunk-eligible while $urandom does not -- the distinction is
    // where the stream lives, not that both are random.
    CHECK_FALSE(ir::tag_info(ir::Inst::Tag::Random).blocks_thunk);
    CHECK(ir::tag_info(ir::Inst::Tag::Urandom).blocks_thunk);
}

// The park that arms the wake word is a property of the opcode, and it is what takes an always
// out of the static subscription of its leading list. A
// park that leaves the word set does not arm it, and nor does anything that does not park.
TEST_CASE("tag_info names the parks that arm the wake word") {
    for (const ir::Inst::Tag t : { ir::Inst::Tag::Wait,
                                   ir::Inst::Tag::ExpectWait,
                                   ir::Inst::Tag::ProcWait,
                                   ir::Inst::Tag::SyncWait }) {
        CHECK(ir::tag_info(t).arms_wake);
        CHECK(ir::tag_info(t).blocks_thunk);
    }
    for (const ir::Inst::Tag t : { ir::Inst::Tag::Delay,
                                   ir::Inst::Tag::TaskCall,
                                   ir::Inst::Tag::TaskCallVirtual,
                                   ir::Inst::Tag::Fork,
                                   ir::Inst::Tag::ExpectWake,
                                   ir::Inst::Tag::SyncCtl,
                                   ir::Inst::Tag::Store,
                                   ir::Inst::Tag::Add }) {
        CHECK_FALSE(ir::tag_info(t).arms_wake);
    }
}

TEST_CASE("an always arms its wake word only where its body parks at a control that does") {
    const Analyzed a = run(R"(
        module top;
          logic clk = 0, d = 0; int x = 0, y = 0, z = 0, w = 0;
          task automatic wait_d; @(posedge d); endtask
          always @(posedge clk) x = x + 1;
          always @(posedge clk) begin @(posedge d); y = y + 1; end
          always @(posedge clk) begin #3 z = z + 1; end
          always @(posedge clk) begin wait_d; w = w + 1; end
          always @(posedge clk) begin wait (d); x = x + 2; end
          initial #10 $finish;
        endmodule
    )");
    // The always blocks, in source order: plain, an event control, a delay, a task that waits
    // (the task parks on a wake word of its own), a `wait` statement.
    std::vector<bool> arms;
    for (size_t k = 0; k < a.mod().processes().size(); ++k) {
        const ir::Process& p = a.mod().processes()[k];
        if (p.activation == ir::Activation::Always && !p.wait_events.empty()) {
            arms.push_back(a.facts.processes[k].arms_wake);
        }
    }
    CHECK(arms == std::vector<bool>{ false, true, false, false, true });
}

TEST_CASE("undriven nets are found and partially-driven nets get a bit mask") {
    const Analyzed a = run(R"(
        module top;
          wire [7:0] floating;
          wire [7:0] half;
          logic [3:0] src;
          assign half[3:0] = src;
          initial src = 4'h5;
        endmodule
    )");

    // Nothing drives `floating` at all.
    CHECK(a.facts.undriven[a.sig("floating")]);
    // `half` has a driver, so it is not whole-signal undriven ...
    CHECK_FALSE(a.facts.undriven[a.sig("half")]);
    // ... but its upper nibble is undriven and powers on z.
    const std::span<const uint64_t> mask = a.facts.undriven_mask(static_cast<ir::Signal>(a.sig("half")));
    REQUIRE(mask.size() == 1);
    CHECK((mask[0] & 0x0f) == 0);    // bits 3:0 driven
    CHECK((mask[0] & 0xf0) == 0xf0); // bits 7:4 undriven
    // A fully undriven net takes the whole-signal path, not a partial mask.
    CHECK(a.facts.undriven_mask(static_cast<ir::Signal>(a.sig("floating"))).empty());
}

TEST_CASE("may_z proves a clean design never-z and tracks a z literal") {
    const Analyzed clean = run(R"(
        module top;
          logic a, b;
          initial begin a = 0; b = a; end
        endmodule
    )");
    CHECK_FALSE(clean.facts.may_z[clean.sig("a")]);
    CHECK_FALSE(clean.facts.may_z[clean.sig("b")]);

    const Analyzed zed = run(R"(
        module top;
          logic [3:0] a, b;
          initial begin a = 4'bz01x; b = a; end
        endmodule
    )");
    CHECK(zed.facts.may_z[zed.sig("a")]);
    // z rides through a plain copy.
    CHECK(zed.facts.may_z[zed.sig("b")]);
}

TEST_CASE("may_z absorption: an arithmetic result is never z even from a z operand") {
    const Analyzed a = run(R"(
        module top;
          logic [3:0] z, sum;
          initial begin z = 4'bzzzz; sum = z + 1; end
        endmodule
    )");
    CHECK(a.facts.may_z[a.sig("z")]);
    // Add emits a zero z plane: a z operand reads as x, so the result is never z.
    CHECK_FALSE(a.facts.may_z[a.sig("sum")]);
    // But it IS may-x, because the absorbed z becomes x.
    CHECK(a.facts.may_x[a.sig("sum")]);
}

TEST_CASE("may_x is clean for 2-state storage and set by an x literal") {
    const Analyzed a = run(R"(
        module top;
          bit [7:0] two_state;
          initial two_state = 8'hAA;
        endmodule
    )");
    // A 2-state signal has no x plane at all.
    CHECK_FALSE(a.facts.may_x[a.sig("two_state")]);

    const Analyzed x = run(R"(
        module top;
          logic [3:0] a, b;
          initial begin a = 4'bx0x0; b = a; end
        endmodule
    )");
    CHECK(x.facts.may_x[x.sig("a")]);
    CHECK(x.facts.may_x[x.sig("b")]);
}

TEST_CASE("a 2-state conversion clears x as well as z") {
    const Analyzed a = run(R"(
        module top;
            logic [3:0] l;
            bit   [3:0] b;
            initial begin
                l = 4'bx0x0;
                b = l;
            end
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("l")]);
    // LRM 6.3.1: the 2-state target keeps only the must plane.
    CHECK_FALSE(a.facts.may_x[a.sig("b")]);
}

TEST_CASE("may_x seeds an unpacked struct by its leaves, not by its Layout") {
    const Analyzed a = run(R"(
        typedef struct { logic [3:0] f; } four_t;
        typedef struct { int n; }         two_t;
        module top;
            four_t four;
            two_t  two;
        endmodule
    )");
    // An unpowered 4-state member powers on x; an unpacked struct reports no plane
    // layout of its own.
    CHECK(a.facts.may_x[a.sig("four")]);
    CHECK_FALSE(a.facts.may_x[a.sig("two")]);
}

// Soundness of may_x: each case routes an x into a sink that is initialized
// (so the v1 register rule does not mark it may-x on its own) and asserts the
// sink may be x. Expected values are LRM-derived; the clause is cited per case.

TEST_CASE("may_x: a function result whose return variable is not assigned on every path") {
    // LRM 13.4.1: the implicit return variable is a variable of the return type;
    // LRM 6.8 Table 6-7: an uninitialized logic variable holds x. f(0) returns x.
    const Analyzed a = run(R"(
        module top;
            function automatic logic [3:0] f(input bit a);
                if (a) f = 4'd1;
            endfunction
            function logic [3:0] g(input bit a);
                if (a) g = 4'd1;
            endfunction
            logic [3:0] sink_a = 4'd0, sink_s = 4'd0;
            initial begin sink_a = f(1'b0); sink_s = g(1'b0); end
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("sink_a")]);
    CHECK(a.facts.may_x[a.sig("sink_s")]);
}

TEST_CASE("may_x: an output formal the body never assigns copies x out") {
    // LRM 13.5: an output is copied to the actual when the subroutine returns;
    // the formal of an automatic subroutine starts at its type default (6.8,
    // Table 6-7: x for logic), so an unassigned one copies out x.
    const Analyzed a = run(R"(
        module top;
            task automatic t(output logic [3:0] o);
            endtask
            function automatic void f(output logic [3:0] o);
            endfunction
            logic [3:0] sink_t = 4'd0, sink_f = 4'd0;
            initial begin t(sink_t); f(sink_f); end
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("sink_t")]);
    CHECK(a.facts.may_x[a.sig("sink_f")]);
}

TEST_CASE("may_x: an out-of-range bit-select reads x even with a known index") {
    // LRM 11.5.1: reading a bit-select whose index is out of the address bounds
    // returns x for a 4-state vector. The index here is 2-state, so it is never
    // x itself.
    const Analyzed a = run(R"(
        module top;
            logic [7:0] v = 8'h00;
            int i = 9;
            logic sink = 1'b0;
            initial sink = v[i];
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("sink")]);
}

TEST_CASE("may_x: a struct initialized only by its member defaults keeps x in the other members") {
    // LRM 7.2.2: a member default initializes only that member; the others keep
    // their type default (6.8 Table 6-7: x for logic).
    const Analyzed a = run(R"(
        typedef struct { logic [3:0] a = 4'd1; logic [3:0] b; } s_t;
        module top;
            s_t s;
            logic [3:0] sink = 4'd0;
            initial sink = s.b;
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("s")]);
    CHECK(a.facts.may_x[a.sig("sink")]);
}

TEST_CASE("may_x: an x written through a virtual interface reaches the member") {
    // LRM 25.9: a virtual interface reference names the instance's own member.
    const Analyzed a = run(R"(
        interface ifc;
            logic [3:0] v = 4'd0;
        endinterface
        module top;
            ifc inst();
            virtual ifc vi;
            logic [3:0] sink = 4'd0;
            initial begin
                vi = inst;
                vi.v = 4'bxxxx;
                sink = inst.v;
            end
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("v")]);
    CHECK(a.facts.may_x[a.sig("sink")]);
}

TEST_CASE("may_x: a subroutine reached through a virtual interface writes the instance the handle names") {
    // LRM 25.9: `vi.setx()` runs the interface's function on the instance vi names,
    // here `b`; the function's body names one representative instance's `v`.
    const Analyzed a = run(R"(
        interface ifc;
            logic [3:0] v = 4'd0;
            function automatic void setx(); v = 4'bxxxx; endfunction
            task automatic setz(); v = 4'bzzzz; endtask
        endinterface
        module top;
            ifc a();
            ifc b();
            virtual ifc vi;
            initial begin
                vi = b;
                vi.setx();
                vi.setz();
            end
        endmodule
    )");
    const auto signals = a.mod().signals();
    for (uint32_t i = 0; i < signals.size(); ++i) {
        if (signals[i].name.ends_with(".v")) {
            INFO(signals[i].name);
            CHECK(a.facts.may_x[i]);
            CHECK(a.facts.may_z[i]);
        }
    }
}

TEST_CASE("may_x: a declaration initializer may read a variable whose initializer has not run") {
    // LRM 6.8 / 10.5: static initializers run before time 0 in an unspecified order,
    // so `a` may read `b` while it still holds x. Found by review.
    const Analyzed a = run(R"(
        module top;
            logic [3:0] a = g();
            logic [3:0] b = 4'd1;
            function logic [3:0] g(); return b; endfunction
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("a")]);
}

TEST_CASE("may_x: $clog2 of an operand with x is x") {
    // LRM 20.8.1 says nothing of an unknown argument; the lowering (lower_clog2)
    // makes the whole result x, so the analysis must allow it.
    const Analyzed a = run(R"(
        module top;
            logic [7:0] a = 8'bxxxx0000;
            integer     c = 0;
            initial c = $clog2(a);
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("c")]);
}

TEST_CASE("may_x: a short-circuit operator or a lazy ?: carries the x of the branch it evaluates") {
    // LRM 11.4.7: 1 && x is x. LRM 11.4.11: a definite condition yields the chosen
    // operand, here a function result left x (13.4.1). Found by xz_fuzz_test (seed 13).
    const Analyzed a = run(R"(
        module top;
            function automatic logic [3:0] f(input bit c);
                if (c) f = 4'd1;
            endfunction
            logic [3:0] u;
            bit         p = 1'b1;
            logic       by_and = 1'b0;
            logic [3:0] by_sel = 4'd0;
            initial begin
                by_and = p && u[0];
                by_sel = p ? f(1'b0) : 4'd0;
            end
        endmodule
    )");
    CHECK(a.facts.may_x[a.sig("by_and")]);
    CHECK(a.facts.may_x[a.sig("by_sel")]);
}

// Exactness of may_x: values no LRM rule lets be x must be proven clean, or every
// consumer of the analysis loses them. Each sink is initialized by its declaration
// and written only with such a value.
TEST_CASE("may_x proves clean what cannot be x") {
    const Analyzed a = run(R"(
        module top;
            function automatic logic [7:0] f(input logic [7:0] a);
                logic [7:0] t = a + 8'd1;  // LRM 6.21: initialized on entry
                f = t;                     // the return variable, written first
            endfunction
            logic [7:0] src = 8'd5;
            logic [7:0] by_fn = 8'd0, by_sel = 8'd0, by_part = 8'd0;
            logic       by_case = 1'b0;
            initial begin
                by_fn   = f(src);
                by_sel  = {7'd0, src[3]};   // LRM 11.5.1: a constant index inside the vector
                by_part = {4'd0, src[7:4]};
                by_case = 4'bx === 4'b0;    // LRM 11.4.5: case equality is never x
            end
        endmodule
    )");
    CHECK_FALSE(a.facts.may_x[a.sig("src")]);
    CHECK_FALSE(a.facts.may_x[a.sig("by_fn")]);
    CHECK_FALSE(a.facts.may_x[a.sig("by_sel")]);
    CHECK_FALSE(a.facts.may_x[a.sig("by_part")]);
    CHECK_FALSE(a.facts.may_x[a.sig("by_case")]);
}

TEST_CASE("design-wide use flags gate scheduler machinery") {
    const Analyzed plain = run("module top; initial $finish; endmodule");
    CHECK_FALSE(plain.facts.uses.strobe);
    CHECK_FALSE(plain.facts.uses.monitor);
    CHECK_FALSE(plain.facts.uses.vcd);

    const Analyzed rich = run(R"(
        module top;
          logic a;
          initial begin
            $dumpfile("x.vcd");
            $dumpvars;
            a = 1;
            $strobe("%0d", a);
            $monitor("%0d", a);
            $finish;
          end
        endmodule
    )");
    CHECK(rich.facts.uses.strobe);
    CHECK(rich.facts.uses.monitor);
    CHECK(rich.facts.uses.vcd);
}

TEST_CASE("per-process read and write sets resolve through select chains") {
    const Analyzed a = run(R"(
        module top;
          logic [7:0] src, dst;
          always @(src) dst[3:0] = src[7:4];
          initial src = 8'h5A;
        endmodule
    )");

    const uint32_t src   = a.sig("src");
    const uint32_t dst   = a.sig("dst");
    bool           found = false;
    for (size_t k = 0; k < a.mod().processes().size(); ++k) {
        if (a.mod().processes()[k].activation != ir::Activation::Always) {
            continue;
        }
        const ir::BodyFacts& b = a.facts.processes[k].body;
        // A part-select read/write attributes to the base signal.
        const bool reads_src = std::find(b.reads.begin(), b.reads.end(), static_cast<ir::Signal>(src)) != b.reads.end();
        const bool writes_dst =
          std::find(b.writes.begin(), b.writes.end(), static_cast<ir::Signal>(dst)) != b.writes.end();
        if (reads_src && writes_dst) {
            found = true;
        }
    }
    CHECK(found);
}

TEST_CASE("comb-fusion verdict rejects a read outside the sensitivity list") {
    // Explicit `@(a)` while reading `b`: a spurious fused run would sample a
    // value the unfused schedule never observes.
    const Analyzed a   = run(R"(
        module top;
          logic a, b, y;
          always @(a) y = a & b;
          initial begin a = 0; b = 0; end
        endmodule
    )");
    bool           saw = false;
    for (size_t k = 0; k < a.mod().processes().size(); ++k) {
        if (a.mod().processes()[k].activation != ir::Activation::Always) {
            continue;
        }
        if (a.facts.processes[k].comb_fuse == ir::CombFuse::ReadOutsideSens) {
            saw = true;
        }
    }
    CHECK(saw);
}

TEST_CASE("comb-fusion verdict accepts a complete always_comb") {
    const Analyzed a        = run(R"(
        module top;
          logic p, q, y;
          always_comb y = p ^ q;
          initial begin p = 0; q = 1; end
        endmodule
    )");
    bool           eligible = false;
    for (size_t k = 0; k < a.mod().processes().size(); ++k) {
        const ir::Process& proc = a.mod().processes()[k];
        if (proc.activation != ir::Activation::Always || proc.wait_events.empty()) {
            continue;
        }
        if (a.facts.processes[k].comb_fuse == ir::CombFuse::Eligible) {
            eligible = true;
            CHECK(a.facts.processes[k].simple_always);
        }
    }
    CHECK(eligible);
}

TEST_CASE("an edge-sensitive process is not comb-fusable") {
    const Analyzed a        = run(R"(
        module top;
          logic clk, d, q;
          always @(posedge clk) q <= d;
          initial begin clk = 0; d = 1; end
        endmodule
    )");
    bool           saw_edge = false;
    for (size_t k = 0; k < a.mod().processes().size(); ++k) {
        if (a.facts.processes[k].comb_fuse == ir::CombFuse::EdgeSensitive) {
            saw_edge = true;
        }
    }
    CHECK(saw_edge);
}

TEST_CASE("a suspending process is not thunk-eligible") {
    const Analyzed a = run(R"(
        module top;
          logic clk, y;
          always @(clk) begin #1 y = ~clk; end
          initial begin clk = 0; #10 $finish; end
        endmodule
    )");
    for (size_t k = 0; k < a.mod().processes().size(); ++k) {
        const ir::Process& proc = a.mod().processes()[k];
        if (proc.activation != ir::Activation::Always || proc.wait_events.empty()) {
            continue;
        }
        // The body contains a #delay, so coroutine elision is impossible.
        CHECK_FALSE(a.facts.processes[k].simple_always);
        CHECK(a.facts.processes[k].comb_fuse == ir::CombFuse::NotSimpleAlways);
    }
}

TEST_CASE("a task output argument drives the actual and the temp behind it") {
    const Analyzed a = run(R"(
        module top;
          logic [7:0] out;
          task set(output logic [7:0] o);
            o = 8'h11;
          endtask
          initial set(out);
        endmodule
    )");
    // The frontend does NOT hand `out` to the task directly: it materializes a
    // `__taskarg` temp as the actual and copies back afterwards. So the temp is
    // what the pointer ABI touches, and the temp is what must keep its z word.
    // Asserting on `out` here would be asserting on the wrong signal -- worth
    // pinning, because a synthesis or LSP consumer reading these facts has to know
    // the actual is a compiler temp rather than the user's variable.
    // Both end up driven: the temp by the callee's copy-out, `out` by the copy-back
    // store the frontend emits at the call site.
    CHECK_FALSE(a.facts.undriven[a.sig("__taskarg0")]);
    CHECK_FALSE(a.facts.undriven[a.sig("out")]);
}

// The InsideSet arm of the value sweep is a real operand join now that
// for_each_operand reaches its members, where it used to be a hardcoded may-x
// with "Ir::operands cannot express its member operands" as the reason.
//
// Deliberately NOT asserted through DesignFacts::may_x here: every 4-state
// signal is may-x regardless, because it holds x before its first assignment,
// and the only signals that report clean are 2-state ones where the result is
// trivially false. So a may_x test on this would pass whatever the arm did. The
// change is pinned instead by the operand-walk properties in operands_test.cpp
// (the walk must reach the selector, both members and both range endpoints) and
// by the whole suite staying green; it becomes observable when a consumer reads
// per-value x, which is S5's abstract interpreter rather than anything today.

namespace {

// The facts of the design's one `initial` or `always` procedure.
const ir::ProcessFacts& procedure(const Analyzed& a) {
    const ir::ProcessFacts* found = nullptr;
    for (size_t k = 0; k < a.mod().processes().size(); ++k) {
        if (a.mod().processes()[k].caller_kind == ir::CallerKind::Allowed) {
            REQUIRE(found == nullptr);
            found = &a.facts.processes[k];
        }
    }
    REQUIRE(found != nullptr);

    return *found;
}

struct Waiting {
    ir::WaitSites sites       = ir::WaitSites::Never;
    bool          live_across = false;
};

// Of the one procedure of a module with these items and the variables `clk`, `d` and `q`.
Waiting waiting(std::string_view items) {
    const Analyzed a =
      run(std::string("module top; logic clk = 0, d = 0, q = 0;\n") + std::string(items) + "\nendmodule\n");
    const ir::ProcessFacts& p = procedure(a);

    return { p.wait_sites, p.live_across };
}

} // namespace

TEST_CASE("a process that waits at one place has one wait site, in a loop too") {
    using Sites = ir::WaitSites;
    for (const std::string_view items : {
           "always @(posedge clk) q <= d;",
           "always @(posedge clk) begin q = d; end",
           "always begin @(posedge clk); q = d; end",
           "initial forever begin @(posedge clk); q = d; end",
           "initial forever begin @(posedge clk or negedge d); q = d; end",
           "initial begin @(posedge clk); q = d; end",
           "initial begin wait (d); q = 1; end",
           "initial begin #10; q = d; end",
           "always #5 clk = ~clk;",
           "initial fork #1 q = 1; #2 q = 0; join",
           "initial begin process p; p = process::self(); p.suspend(); end",
         }) {
        CAPTURE(items);
        const Waiting w = waiting(items);
        CHECK(w.sites == Sites::One);
        CHECK_FALSE(w.live_across);
    }
}

// LRM 9.3.2, 9.4.5. Neither a `join_none` nor a nonblocking assignment holds up the process, and
// the waits of a forked process are that process's own.
TEST_CASE("what does not hold up a process is no wait site of it") {
    using Sites = ir::WaitSites;
    CHECK(waiting("initial q = d;").sites == Sites::Never);
    CHECK(waiting("initial begin fork #5 q = 1; join_none q = 0; end").sites == Sites::Never);
    CHECK(waiting("initial begin q <= @(posedge clk) d; q <= #3 d; end").sites == Sites::Never);
    CHECK(waiting("always @(posedge clk) fork @(posedge d) q = 1; join_none").sites == Sites::One);
}

TEST_CASE("a process that waits at two places has several wait sites") {
    for (const std::string_view items : {
           "always @(posedge clk) begin @(posedge d); q = 1; end",
           "always @(posedge clk) #3 q = d;",
           "initial begin #5; forever #10 clk = ~clk; end",
           "always @(posedge clk) fork q = 1; join",
           // LRM 14.11. `##0` waits only if the clocking event has not occurred in the time
           // step, and `##n` for n events, so the two are separate places.
           "default clocking cb @(posedge clk); endclocking\n"
           "initial begin ##2; q = 1; end",
         }) {
        CAPTURE(items);
        CHECK(waiting(items).sites == ir::WaitSites::Several);
    }
}

// LRM 13.3. A task may wait; a call of one that cannot wait does not.
TEST_CASE("a call of a task is a wait site only where the task can wait") {
    using Sites             = ir::WaitSites;
    const std::string quick = "task automatic quick; q = d; endtask\n";
    const std::string slow  = "task automatic slow; @(posedge clk); endtask\n";
    CHECK(waiting(quick + "initial quick;").sites == Sites::Never);
    CHECK(waiting(quick + "always @(posedge clk) quick;").sites == Sites::One);
    CHECK(waiting(quick + "initial forever begin @(posedge clk); quick; end").sites == Sites::One);
    CHECK(waiting(slow + "initial slow;").sites == Sites::InCallee);
    CHECK(waiting(slow + "task automatic outer; slow; endtask\ninitial outer;").sites == Sites::InCallee);
    CHECK(waiting(slow + "always @(posedge clk) slow;").sites == Sites::Several);
    // The fork is the task's own; the caller waits for the task, which does not wait.
    CHECK(waiting("task automatic spawn; fork #1 q = 1; join_none endtask\ninitial spawn;").sites == Sites::Never);
}

// LRM 8.20. The call can run any override of the receiver's class.
TEST_CASE("a virtual task call waits where an override can") {
    const Analyzed a = run(R"(
        module top;
          class base; virtual task step(); endtask endclass
          class slow extends base; virtual task step(); #1; endtask endclass
          base h;
          initial begin h = slow::new; h.step(); end
        endmodule
    )");
    CHECK(procedure(a).wait_sites == ir::WaitSites::InCallee);
}

TEST_CASE("what a process computed before its one wait and uses after it is live across") {
    for (const std::string_view items : {
           // LRM 9.4.5. The right side is evaluated before the wait and assigned after it.
           "initial q = @(posedge clk) d;",
           "always begin q = @(posedge clk) d; end",
           "initial q = #5 d;",
           "initial begin automatic logic t = d; @(posedge clk); q = t; end",
           // LRM 12.7.3. The count is evaluated once and counted down over the waits.
           "initial repeat (3) @(posedge clk);",
           "initial begin repeat (3) @(posedge clk); q = 1; end",
         }) {
        CAPTURE(items);
        const Waiting w = waiting(items);
        CHECK(w.sites == ir::WaitSites::One);
        CHECK(w.live_across);
    }
}

// LRM 6.21. A variable of a static procedure keeps its value in storage of its own, and an
// `automatic` one that each activation writes anew after the wait holds nothing across it.
TEST_CASE("static variables and locals made after the wait are not live across it") {
    CHECK_FALSE(waiting("initial begin logic t; t = d; @(posedge clk); q = t; end").live_across);
    CHECK_FALSE(
      waiting("initial forever begin @(posedge clk); begin automatic logic t = d; q = t; end end").live_across);
}
