// Concurrent assertions (LRM 16): the front-end's lowering to ir::AssertionMonitor.
//
// These check the tables clotho hands the backend, because that is the contract
// between the two halves and it is the part libsva's own tests cannot see. The
// temporal semantics themselves are already verified inside libsva by differential
// and mutation testing, and the automaton step's codegen has its own oracle; see
// docs/design/concurrent-assertions.md §11.

#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"
#include "ir/Module.h"

using namespace clotho;

namespace {

// Lowers `source` and hands back the module. A concurrent assertion is emitted
// now, so an ok lowering is the normal case; the helper still tolerates a failed
// one, because the refusal tests below check the module was built up to the point
// the guard fired.
const ir::Module& lower_for_monitor(std::string_view source, LowerResult& out) {
    out = lower_text(source);
    REQUIRE(out.module != nullptr);
    return *out.module;
}

// The one shape Phase 2 targets.
constexpr std::string_view implication = R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b);
endmodule
)";

} // namespace

TEST_CASE("a nonoverlapping implication lowers to a trigger and an obligation") {
    LowerResult r;
    const ir::Module& m = lower_for_monitor(implication, r);

    REQUIRE(m.monitors.size() == 1);
    const ir::AssertionMonitor& mon = m.monitors[0];

    CHECK(mon.kind == ir::AssertionKind::Assert);
    // A property with no strong()/weak() is weak by default in an assert
    // (LRM 16.12.2), so a pending attempt holds when the trace ends.
    CHECK(mon.strength == ir::AssertionStrength::Weak);
    CHECK(mon.edge == ir::Edge::Positive);

    // `|=>` seeds the obligation the cycle after the trigger matches.
    CHECK(mon.has_trigger);
    CHECK_FALSE(mon.overlap);

    // One letter each side, so one state each.
    CHECK(mon.trigger.state_count == 1);
    CHECK(mon.obligation.state_count == 1);
    CHECK(mon.obligation.words == 1);
    // The obligation's longest match is one cycle, so one attempt can be pending.
    CHECK(mon.depth == 1);

    // The single obligation state both begins and completes a match, and has no
    // successor.
    CHECK(mon.obligation.first[0] == 1);
    CHECK(mon.obligation.last[0] == 1);
    CHECK(mon.obligation.follow[0] == 0);

    // Two atoms plus the constant-false disable condition, which is a real root
    // rather than an absent edge.
    CHECK(mon.roots.empty()); // the caller fills these when it emits them
    REQUIRE(r.module != nullptr);
    CHECK(mon.reset_root < 3);

    // Guard 0 is the empty cube and guard 1 the reserved unsatisfiable one, so a
    // real guard starts at 2.
    REQUIRE(mon.cubes.size() >= 3);
    CHECK(mon.cubes[0].len == 0);
    // Every state names a guard in range, and every literal a root in range.
    for (const uint32_t guard : mon.obligation.guard_of) {
        REQUIRE(guard < mon.cubes.size());
        const ir::AssertionCube& cube = mon.cubes[guard];
        for (uint32_t i = 0; i < cube.len; i++) {
            CHECK(mon.literals[cube.start + i].root < 3);
            // Clotho emits negation normal form, so no cube literal is negated:
            // a negated term is its own atom (concurrent-assertions.md §5.3).
            CHECK_FALSE(mon.literals[cube.start + i].negated);
        }
    }

    // guard_states is the transpose of guard_of, and is what lets a backend fold
    // the satisfied mask over guards instead of gathering per state.
    REQUIRE(mon.obligation.guard_states.size() == mon.cubes.size() * mon.obligation.words);
    for (uint32_t state = 0; state < mon.obligation.state_count; state++) {
        const uint32_t guard = mon.obligation.guard_of[state];
        CHECK((mon.obligation.guard_states[guard] >> state & 1) == 1);
    }
}

TEST_CASE("an overlapping implication differs only in when it seeds") {
    LowerResult r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |-> b);
endmodule
)", r);
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.monitors[0].has_trigger);
    CHECK(m.monitors[0].overlap);
}

TEST_CASE("a bare sequence property has no trigger and starts every cycle") {
    LowerResult r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a ##1 b);
endmodule
)", r);
    REQUIRE(m.monitors.size() == 1);
    const ir::AssertionMonitor& mon = m.monitors[0];
    CHECK_FALSE(mon.has_trigger);
    // Two letters, so two states, and the longest match spans two cycles.
    CHECK(mon.obligation.state_count == 2);
    CHECK(mon.depth == 2);
    // State 0 begins a match and state 1 completes it.
    CHECK(mon.obligation.first[0] == 0b01);
    CHECK(mon.obligation.last[0] == 0b10);
    CHECK(mon.obligation.follow[0] == 0b10);
}

TEST_CASE("a delay range adds a filler state per cycle it may skip") {
    LowerResult r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a ##[1:3] b);
endmodule
)", r);
    REQUIRE(m.monitors.size() == 1);
    const ir::AssertionMonitor& mon = m.monitors[0];
    // `a`, `b`, and two filler states for the cycles the delay may skip.
    CHECK(mon.obligation.state_count == 4);
    CHECK(mon.depth == 4);
}

TEST_CASE("strong() flips what a pending attempt does at end of trace") {
    LowerResult r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) strong(a ##1 b));
endmodule
)", r);
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.monitors[0].strength == ir::AssertionStrength::Strong);
}

TEST_CASE("negation normal form gives a negated term its own atom") {
    LowerResult r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) !(a && b) |=> c);
endmodule
)", r);
    REQUIRE(m.monitors.size() == 1);
    const ir::AssertionMonitor& mon = m.monitors[0];
    // De Morgan turns `!(a && b)` into `!a || !b`, so the antecedent's guard is a
    // disjunction — which a cube cannot split, making it one literal over one root
    // whose expression is the whole disjunction.
    REQUIRE(mon.trigger.state_count == 1);
    const ir::AssertionCube& cube = mon.cubes[mon.trigger.guard_of[0]];
    CHECK(cube.len == 1);
    CHECK_FALSE(mon.literals[cube.start].negated);
}

TEST_CASE("disable iff becomes the reset root") {
    LowerResult r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, rst, a, b;
  ap: assert property (@(posedge clk) disable iff (rst) a |=> b);
endmodule
)", r);
    REQUIRE(m.monitors.size() == 1);
    const ir::AssertionMonitor& mon = m.monitors[0];
    // rst is a real atom now rather than a constant, so it occupies a root of its
    // own alongside a and b.
    CHECK(mon.reset_root < 3);
}

// -- Monitor emission (LRM 16, concurrent-assertions.md 7) -------------------
//
// The automaton step is emitted as ordinary clotho IR from the front end: hidden
// two-state signals hold the state, and the per-cycle protocol becomes masks and
// selects over compile-time constant rows. These check the shape of what a
// monitor costs and what it is allowed to read; the temporal semantics are
// libsva's, and the step's arithmetic follows its differential-tested reference.

namespace {

const ir::SignalInfo* find_signal(const ir::Module& m, std::string_view name) {
    for (const ir::SignalInfo& s : m.signals()) {
        if (s.name == name) {
            return &s;
        }
    }
    return nullptr;
}

uint32_t state_width(const ir::Module& m, std::string_view name) {
    const ir::SignalInfo* s = find_signal(m, name);
    REQUIRE(s != nullptr);
    // A state mask is a set, never a design value, so it carries no x/z.
    CHECK(m.pool.layout(s->type).domain == ir::Domain::Two);
    return m.pool.layout(s->type).width;
}

size_t activation_count(const ir::Module& m, ir::Activation want) {
    size_t n = 0;
    for (const ir::Process& p : m.processes()) {
        n += p.activation == want ? 1 : 0;
    }
    return n;
}

// The one Observed process a monitor contributes. A design that is nothing but
// an assertion has no other: nothing else clotho emits runs in Observed, so the
// region holds exactly the monitors.
const ir::Process& monitor_process(const ir::Module& m) {
    const ir::Process* found = nullptr;
    for (const ir::Process& p : m.processes()) {
        if (p.activation == ir::Activation::Observed) {
            REQUIRE(found == nullptr);
            found = &p;
        }
    }
    REQUIRE(found != nullptr);
    return *found;
}

bool touches(const ir::Module& m, const ir::Process& p, std::string_view name) {
    for (size_t i = 0; i < p.ir.inst_count(); i++) {
        const auto idx = static_cast<ir::Index>(i);
        if (p.ir.tag(idx) == ir::Inst::Tag::Signal &&
            m.signal(p.ir.payload(idx).signal).name == name) {
            return true;
        }
    }
    return false;
}

bool has_tag(const ir::Process& p, ir::Inst::Tag want) {
    for (size_t i = 0; i < p.ir.inst_count(); i++) {
        if (p.ir.tag(static_cast<ir::Index>(i)) == want) {
            return true;
        }
    }
    return false;
}

// The same, across every lowered function. An action block is a synthetic
// zero-formal task rather than a process, so its body is not reachable through
// monitor_process.
bool any_function_has_tag(const ir::Module& m, ir::Inst::Tag want) {
    for (size_t k = 0; k < m.function_count(); k++) {
        const ir::Ir& ir = m.function(static_cast<ir::FunctionId>(k)).ir;
        for (size_t i = 0; i < ir.inst_count(); i++) {
            if (ir.tag(static_cast<ir::Index>(i)) == want) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

TEST_CASE("a nonoverlapping implication emits a monitor process and its state") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(implication, r);
    CHECK(r.ok);

    REQUIRE(m.monitors.size() == 1);
    const ir::Process& p = monitor_process(m);
    // One cycle is one clock edge. An Observed process is resumed once per time
    // slot rather than woken by an event, so the wait list records which event
    // delimits the cycle while the body detects the edge itself; nothing else may
    // step the monitor -- not even time zero, which is why it does not self-start.
    REQUIRE(p.wait_events.size() == 1);
    CHECK(p.wait_events[0].signal == m.monitors[0].clock);
    CHECK(p.wait_events[0].edge == ir::Edge::Positive);
    CHECK_FALSE(p.self_start);

    // One letter each side, so a one-state mask each, and one attempt at a time.
    CHECK(state_width(m, "sva.0.trig") == 1);
    CHECK(state_width(m, "sva.0.pend0") == 1);
    CHECK(state_width(m, "sva.0.occ") == 1);
    CHECK(state_width(m, "sva.0.fired") == 1);
    CHECK(find_signal(m, "sva.0.pend1") == nullptr);

    // The roots stay values inside this process, so nothing indexes back into a
    // body the monitor owns.
    CHECK(m.monitors[0].roots.empty());
}

TEST_CASE("the monitor reads sampled shadows, and the disable condition live") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, rst, a, b;
  ap: assert property (@(posedge clk) disable iff (rst) a |=> b);
endmodule
)", r);
    CHECK(r.ok);

    const ir::Process& p = monitor_process(m);
    // LRM 16.5: an assertion expression reads the value a variable held before
    // this step's updates, so the step names shadows and never the live slots.
    CHECK(touches(m, p, "sva.shadow.a"));
    CHECK(touches(m, p, "sva.shadow.b"));
    CHECK_FALSE(touches(m, p, "a"));
    CHECK_FALSE(touches(m, p, "b"));
    // LRM 16.15: `disable iff` is the one condition deliberately not sampled.
    CHECK(touches(m, p, "rst"));
    CHECK_FALSE(touches(m, p, "sva.shadow.rst"));
}

TEST_CASE("a bare sequence property keeps no trigger state") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a ##1 b);
endmodule
)", r);
    CHECK(r.ok);

    // No antecedent: an attempt starts every cycle, so there is nothing to
    // remember about a trigger and no `fired` to carry into the next one.
    CHECK(find_signal(m, "sva.0.trig") == nullptr);
    CHECK(find_signal(m, "sva.0.fired") == nullptr);
    // Two letters, so a two-state mask, and two attempts can be pending at once.
    CHECK(state_width(m, "sva.0.pend0") == 2);
    CHECK(state_width(m, "sva.0.pend1") == 2);
    CHECK(state_width(m, "sva.0.occ") == 2);
    CHECK(find_signal(m, "sva.0.pend2") == nullptr);
}

TEST_CASE("two assertions in one module get separate state and separate processes") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b);
  bp: assert property (@(posedge clk) b |=> a);
endmodule
)", r);
    CHECK(r.ok);

    REQUIRE(m.monitors.size() == 2);
    // Named by position in the monitor table, so two assertions cannot collide.
    CHECK(find_signal(m, "sva.0.pend0") != nullptr);
    CHECK(find_signal(m, "sva.1.pend0") != nullptr);
    CHECK(activation_count(m, ir::Activation::Observed) == 2);
    // Both assertions sample the same two variables, and a shadow is shared.
    size_t shadows = 0;
    for (const ir::SignalInfo& s : m.signals()) {
        shadows += s.name.starts_with("sva.shadow.") ? 1 : 0;
    }
    CHECK(shadows == 2);
}

TEST_CASE("only a strong property drains its obligations at end of trace") {
    // LRM 16.12.2: an attempt still pending when the trace ends holds for a weak
    // property and fails for a strong one, so only the strong one needs a Final
    // process to report it.
    LowerResult       weak;
    const ir::Module& wm = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a ##1 b);
endmodule
)", weak);
    CHECK(weak.ok);
    CHECK(activation_count(wm, ir::Activation::Final) == 0);

    LowerResult       strong;
    const ir::Module& sm = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) strong(a ##1 b));
endmodule
)", strong);
    CHECK(strong.ok);
    CHECK(activation_count(sm, ir::Activation::Final) == 1);
}

TEST_CASE("a cover counts matches where an assert reports failures") {
    LowerResult       cov;
    const ir::Module& cm = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  cp: cover property (@(posedge clk) a ##1 b);
endmodule
)", cov);
    CHECK(cov.ok);

    // A cover has no failure verdict (LRM 16.12.6): it tallies matches, and with
    // no action block it schedules nothing into the Reactive region at all.
    CHECK(find_signal(cm, "sva.0.cov") != nullptr);
    CHECK(state_width(cm, "sva.0.cov") == 32);
    CHECK_FALSE(has_tag(monitor_process(cm), ir::Inst::Tag::ReactivePend));

    LowerResult       as;
    const ir::Module& am = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a ##1 b);
endmodule
)", as);
    CHECK(as.ok);
    CHECK(find_signal(am, "sva.0.cov") == nullptr);
    // The default failure report is the implicit fail action (LRM 16.14.1), so it
    // takes the same route as a written one: pended into Reactive, never inline.
    CHECK(has_tag(monitor_process(am), ir::Inst::Tag::ReactivePend));
    CHECK_FALSE(has_tag(monitor_process(am), ir::Inst::Tag::Severity));
}

TEST_CASE("an assertion action block becomes reactive-region code") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b) else $error("custom fail msg");
endmodule
)", r);
    CHECK(r.ok);

    // LRM 4.4.2.5: a property is evaluated in Observed and the pass / fail code it
    // triggers is scheduled into Reactive. The monitor is the Observed half.
    const ir::Process& p = monitor_process(m);
    CHECK(p.activation == ir::Activation::Observed);

    // Still one step per clock edge, but the edge is now detected against the
    // monitor's own one-slot clock history rather than by a sensitivity list.
    CHECK(state_width(m, "sva.0.clk") == 1);

    // The action is scheduled, never run inline: its $error lives in the
    // synthesized task, so the monitor body itself reports nothing.
    CHECK(has_tag(p, ir::Inst::Tag::ReactivePend));
    CHECK_FALSE(has_tag(p, ir::Inst::Tag::Severity));
}

TEST_CASE("a cover property runs its pass action on a match") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  cp: cover property (@(posedge clk) a ##1 b) $display("hit");
endmodule
)", r);
    CHECK(r.ok);

    // A cover's action block is its match action (LRM 16.12.6). It still tallies,
    // and the action is pended exactly like an assert's -- which is what orders
    // the print after the same edge's Active-region output instead of racing it.
    CHECK(find_signal(m, "sva.0.cov") != nullptr);
    CHECK(has_tag(monitor_process(m), ir::Inst::Tag::ReactivePend));
}

TEST_CASE("a restrict is lowered in full and then says nothing") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  // Unlabelled: slang's module-item parser accepts a label only ahead of
  // assert / assume / cover, so `rp: restrict ...` is a parse error there.
  restrict property (@(posedge clk) a |=> b);
endmodule
)", r);
    CHECK(r.ok);

    // Lowered in full: `restrict` constrains a FORMAL tool's input space and the
    // LRM gives it no simulation verdict, but that is a reason to emit no report,
    // not a reason to drop the property. The monitor exists, so the temporal
    // expression was really bound and anything libsva cannot handle inside one is
    // still refused rather than waved through.
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.monitors[0].kind == ir::AssertionKind::Restrict);
    CHECK(m.monitors[0].has_trigger);

    // And then silent: no verdict pended into Reactive, no report inline, and no
    // tally -- the three things the other kinds do.
    CHECK_FALSE(has_tag(monitor_process(m), ir::Inst::Tag::ReactivePend));
    CHECK_FALSE(has_tag(monitor_process(m), ir::Inst::Tag::Severity));
    CHECK(find_signal(m, "sva.0.cov") == nullptr);
    CHECK(activation_count(m, ir::Activation::Final) == 0);
}

// -- Loud refusals ----------------------------------------------------------
//
// Every shape libsva cannot lower, and every shape clotho has not wired up, must
// be refused with a message rather than accepted. CLAUDE.md forbids silently
// accepting a construct that is not correctly lowered.

namespace {

void refuses(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find(needle) != std::string::npos,
                  r.diagnostic_text());
}

} // namespace

TEST_CASE("an unbounded obligation is refused, naming the cause") {
    // `##[1:$]` in a consequent has no bounded longest match, so the number of
    // concurrent obligations is unbounded and the automaton cannot track it.
    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> ##[1:$] b);
endmodule
)", "no bounded longest match");
}

TEST_CASE("a nested implication in a consequent is refused") {
    refuses(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) a |=> (b |=> c));
endmodule
)", "itself an implication");
}

TEST_CASE("an assertion with no clocking event and nothing to infer from is refused") {
    // An `initial` with no timing control offers 16.14.6 no candidate event, and
    // there is no default clocking block, so the assertion has no clock at all.
    // slang's own analysis is what catches this one -- clotho's guard sits behind
    // it as a backstop -- but the requirement is only that it stay loud, so the
    // needle is the wording both share.
    refuses(R"(
module t;
  bit clk, a, b;
  initial ap: assert property (a |=> b);
endmodule
)", "clocking event");

    // Same, with the clock present but disqualified: LRM 16.14.6 only infers an
    // event whose terms appear nowhere else in the procedure, and here `clk` is
    // also read into `seen`. Nothing is inferable, so this must not quietly pick
    // `clk` anyway.
    refuses(R"(
module t;
  bit clk, a, b, seen;
  always @(posedge clk) begin
    seen <= clk;
    assert property (a |=> b);
  end
endmodule
)", "clocking event");
}

TEST_CASE("a nonblocking assignment in an action block lowers, for Re-NBA to commit") {
    // LRM 4.4.2.8 gives the reactive region set its own update region, so this is
    // legal rather than refused: the store stages like any other nonblocking
    // assignment and the backend's re_nba.commit applies it after the Reactive
    // and Re-Inactive regions settle, still inside this time slot.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b, flag;
  ap: assert property (@(posedge clk) a |=> b) else flag <= 1;
endmodule
)", r);
    REQUIRE(r.ok);

    // The action block lowers to a synthetic zero-formal task rather than a
    // process, so the store has to be looked for among the functions. Checking it
    // survived lowering is the point: dropping it silently is the failure this
    // guards, now that no refusal stands in the way.
    CHECK(any_function_has_tag(m, ir::Inst::Tag::StoreNb));
    // Still pended into Reactive -- the region it commits from is what changed,
    // not the region it runs in.
    CHECK(has_tag(monitor_process(m), ir::Inst::Tag::ReactivePend));
}

TEST_CASE("a nonzero delay in an action block is refused, but a #0 is not") {
    // Reactive code may suspend only where a reactive region can resume it. LRM
    // 4.4.2.7 gives `#0` Re-Inactive, which promotes back into Reactive at the
    // same instant; `#5` would come back through the wheel, which pushes onto the
    // Active ring. So the gate is on the amount being zero, not on it being a
    // delay -- the two must not be conflated.
    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b) else #5 $error("late");
endmodule
)", "a nonzero delay in an assertion action block");

    // A run-time amount is refused for the same reason: it is not provably zero.
    refuses(R"(
module t;
  bit clk, a, b;
  int d;
  ap: assert property (@(posedge clk) a |=> b) else #d $error("late");
endmodule
)", "a nonzero delay in an assertion action block");

    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b) else #0 $error("late");
endmodule
)", r);
    CHECK(r.ok);
    CHECK(has_tag(monitor_process(m), ir::Inst::Tag::ReactivePend));
}

TEST_CASE("an event control in an action block is refused") {
    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b) else @(posedge clk) $error("late");
endmodule
)", "an event control in an assertion action block");
}

TEST_CASE("property operators libsva has no tag for are refused") {
    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a until b);
endmodule
)", "not supported yet");
}

TEST_CASE("first_match determinises its operand, in the position where it counts") {
    // `first_match` was the last sequence-layer operator of LRM 16.9 without a
    // libsva tag, so there is no longer a "no tag" case at the sequence layer to
    // test -- the property layer keeps its own, above.
    //
    // The ANTECEDENT is deliberate, and should survive whoever edits this. In a
    // consequent, or as a bare top-level sequence property, `first_match` cannot
    // change a verdict at all: a sequence property holds the moment its sequence
    // completes a match, and the earliest match is exactly the one `first_match`
    // keeps. Only an antecedent, where every match seeds its OWN obligation,
    // makes the suppression observable. See concurrent-assertions.md 9.2.
    //
    // What is checked here is that the operand's automaton was really rebuilt.
    // libsva lowers `first_match` by DETERMINISING its operand rather than by
    // combining automata, because whether a match survives depends on whether a
    // shorter one covers the same cycles. So a lowering that quietly dropped the
    // operator -- the one mutant a consequent-position test cannot catch -- would
    // leave the trigger automaton identical to the bare operand's. It must not be.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) first_match(a ##[1:2] b) |=> c);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    REQUIRE(m.monitors[0].has_trigger);

    LowerResult       plain_r;
    const ir::Module& plain = lower_for_monitor(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) (a ##[1:2] b) |=> c);
endmodule
)", plain_r);
    REQUIRE(plain_r.ok);
    REQUIRE(plain.monitors.size() == 1);

    // The subset construction over `a ##[1:2] b` costs a state: the two matches
    // that the bare operand keeps apart have to be told apart by the automaton
    // itself before the longer one can be dropped.
    CHECK(m.monitors[0].trigger.state_count > plain.monitors[0].trigger.state_count);
    // tests/sva/diff_firstmatch.sv is the behavioural half: the same antecedent
    // on a trace where suppression removes three obligations, agreeing with both
    // oracles at 4 reports where the operator-free design reports 7.
}

TEST_CASE("first_match with match items is refused") {
    // Match items assign to local variables on a match (LRM 16.10), and libsva's
    // automaton is a plain state set with no per-attempt data to assign into.
    refuses(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) first_match(a ##[1:2] b, $display("m")) |=> c);
endmodule
)", "sequence match items are not supported yet");

    // The same property without the match item lowers, so the refusal above is
    // attributable to the match item and not to the operator around it.
    LowerResult r;
    lower_for_monitor(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) first_match(a ##[1:2] b) |=> c);
endmodule
)", r);
    CHECK(r.ok);
}

TEST_CASE("a multiclock assertion is refused") {
    refuses(R"(
module t;
  bit clk, fast, a, b;
  ap: assert property (@(posedge clk) a |=> @(posedge fast) b);
endmodule
)", "not supported yet");
}

// -- A clock declared inside a sequence or property (LRM 16.13.1) -----------
//
// `sequence s; @(posedge clk) a ##1 b; endsequence` puts the assertion's only
// clocking event below the instantiation, where peeling the top of the property
// spec cannot see it. Clock flow carries it out over the whole assertion, and
// the nested event is then stepped over rather than treated as a second clock.
// tests/sva/diff_seqclock.sv is the differential half of this.

TEST_CASE("a sequence carrying its own clock clocks the assertion that uses it") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, gate, a, b, c;
  sequence sab;
    @(negedge clk) a ##1 b;
  endsequence
  property pbc;
    @(negedge clk) b |=> c;
  endproperty
  ap: assert property (sab);
  bp: assert property (sab |=> @(negedge clk) c);
  cp: assert property (pbc);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 3);

    // The edge matters as much as the signal: a resolver that found `clk` but
    // defaulted the edge would halve the sample rate and still look right here.
    // `gate` is in scope and unused, so nothing can be arriving from a
    // design-wide guess either.
    //
    // `bp` is also where equivalence earns its keep. A clock does not flow from
    // an antecedent into a consequent (16.13.1 hands the consequent the clock
    // from outside the operator, and there is none), so the consequent spells
    // the event a second time -- two separately bound TimingControl objects
    // that a pointer comparison would call two clocks.
    for (const ir::AssertionMonitor& mon : m.monitors) {
        CHECK(m.signal(mon.clock).name == "clk");
        CHECK(mon.edge == ir::Edge::Negative);
    }
    // The bare sequence is a sequence property; the other two are implications,
    // so the nested event was stepped over at both layers.
    CHECK_FALSE(m.monitors[0].has_trigger);
    CHECK(m.monitors[1].has_trigger);
    CHECK(m.monitors[2].has_trigger);
}

TEST_CASE("a clock in the body beats one inferred from the procedure") {
    // 16.14.6 inference is the last resort, not the first: the procedure offers
    // `posedge gate` and the sequence declares `negedge clk`, and the declared
    // one is the assertion's.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, gate, a, b;
  sequence sab;
    @(negedge clk) a ##1 b;
  endsequence
  always @(posedge gate) assert property (sab);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.signal(m.monitors[0].clock).name == "clk");
    CHECK(m.monitors[0].edge == ir::Edge::Negative);
}

TEST_CASE("one sequence used twice is one clock, not two") {
    // Two uses of one declaration, which slang happens to bind to a single
    // shared TimingControl -- so this does not pin equivalence-over-identity the
    // way `bp` above does. What it pins is that the resolver's choice survives
    // being met twice on the way down, instead of the second encounter reading
    // as a second clock.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  sequence sab;
    @(posedge clk) a ##1 b;
  endsequence
  ap: assert property (sab ##1 sab);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.signal(m.monitors[0].clock).name == "clk");
    CHECK(m.monitors[0].edge == ir::Edge::Positive);
}

TEST_CASE("two different clocks reached through named declarations are refused") {
    // The clock hoist must not turn a genuinely multiclocked assertion into a
    // single-clocked one by picking whichever event it happened to find first.
    refuses(R"(
module t;
  bit clk, fast, a, b;
  sequence slow;
    @(posedge clk) a ##1 b;
  endsequence
  sequence quick;
    @(posedge fast) b ##1 a;
  endsequence
  ap: assert property (slow ##1 quick);
endmodule
)", "multiclock");
}

TEST_CASE("an explicit clock on the assertion wins over one in the body") {
    // Precedence is observable through the conflict it creates. The assertion
    // says posedge and the sequence says negedge; because the assertion's is the
    // one chosen, the sequence's is a second clock and the whole thing is
    // refused. Had the body's won, this would have lowered on negedge.
    refuses(R"(
module t;
  bit clk, a, b;
  sequence sab;
    @(negedge clk) a ##1 b;
  endsequence
  ap: assert property (@(posedge clk) sab);
endmodule
)", "multiclock");

    // And when the two agree, the nested one is stepped over rather than
    // refused for being nested at all.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  sequence sab;
    @(posedge clk) a ##1 b;
  endsequence
  ap: assert property (@(posedge clk) sab);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.signal(m.monitors[0].clock).name == "clk");
    CHECK(m.monitors[0].edge == ir::Edge::Positive);
}

TEST_CASE("a function call in an assertion expression is refused") {
    // Sampling captures the variables an expression names, and clotho does not
    // trace a subroutine body, so a call would read live state from the middle of
    // a sampled expression.
    refuses(R"(
module t;
  bit clk, a, b;
  function automatic bit f(bit x);
    return !x;
  endfunction
  ap: assert property (@(posedge clk) f(a) |=> b);
endmodule
)", "function call in a concurrent assertion expression");
}

TEST_CASE("a sequence method is refused by name, not as a stray function call") {
    // `.triggered` and `.matched` are calls only syntactically. Both report on the
    // attempts of the NAMED SEQUENCE they are called on, which would need that
    // sequence stepped as an automaton of its own -- nothing to do with the
    // sampling rule the generic call refusal is about. A reader told "a function
    // call ... would not be sampled" goes looking for the wrong thing.
    constexpr std::string_view triggered = R"(
module t;
  bit clk, a, b, c;
  sequence sab;
    a ##1 b;
  endsequence
  ap: assert property (@(posedge clk) sab.triggered |=> c);
endmodule
)";
    refuses(triggered, "`.triggered` on a named sequence");

    // `.matched` is the same method across a clock boundary; slang rejects it
    // outside an assertion expression, so this is the only place it can appear.
    refuses(R"(
module t;
  bit clk, a, b, c;
  sequence sab;
    a ##1 b;
  endsequence
  ap: assert property (@(posedge clk) sab.matched |=> c);
endmodule
)", "`.matched` on a named sequence");

    // Outside an assertion expression the same call reaches the system-function
    // tail instead, which would have named no feature at all.
    refuses(R"(
module t;
  bit clk, a, b, hit;
  sequence sab;
    a ##1 b;
  endsequence
  always @(posedge clk) hit <= sab.triggered;
endmodule
)", "`.triggered` on a named sequence");
}

// -- Inferred clocking (LRM 16.14.6) ----------------------------------------
//
// A property with no clocking event of its own takes the one from the procedure
// it sits in. slang's analysis pass does the inference; these check that clotho
// reads it and that what reaches the monitor is the enclosing procedure's clock
// -- both the signal and the edge, since defaulting the edge to posedge would
// pass a signal-only check while silently halving the sample rate.
// tests/sva/diff_inferclk.sv is the differential half of this.

TEST_CASE("an assertion in a clocked procedure infers that procedure's clock") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  always @(posedge clk) assert property (a |=> b);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);

    const ir::AssertionMonitor& mon = m.monitors[0];
    CHECK(m.signal(mon.clock).name == "clk");
    CHECK(mon.edge == ir::Edge::Positive);
    // The inferred clock is not the only signal in scope, so the check above
    // would also pass by accident if the monitor were stepped by nothing at all.
    CHECK(mon.has_trigger);
    CHECK_FALSE(mon.overlap);
}

TEST_CASE("an inferred clock carries the procedure's edge, not a default") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, gate, a, b;
  always @(posedge gate) assert property (a |-> b);
  always @(negedge clk) assert property (a |=> b);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 2);

    // Two procedures, two different clocks and two different edges: each monitor
    // must take its own, so neither the signal nor the edge can be coming from a
    // single design-wide guess.
    CHECK(m.signal(m.monitors[0].clock).name == "gate");
    CHECK(m.monitors[0].edge == ir::Edge::Positive);
    CHECK(m.signal(m.monitors[1].clock).name == "clk");
    CHECK(m.monitors[1].edge == ir::Edge::Negative);
}

TEST_CASE("a reset flop infers the clock and not the reset") {
    // The pervasive testbench shape. Two events are in the list, and 16.14.6
    // picks the one whose terms the body does not otherwise read: the body tests
    // `rst_n`, so `negedge rst_n` is disqualified and `posedge clk` is left. This
    // is the case a "just take the procedure's timing control" shortcut gets
    // wrong, because the timing control here is the whole two-event list.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, rst_n, a, b;
  int unsigned n;
  always @(posedge clk or negedge rst_n) begin
    if (!rst_n) n <= 0;
    else n <= n + 1;
    assert property (a |=> b);
  end
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.signal(m.monitors[0].clock).name == "clk");
    CHECK(m.monitors[0].edge == ir::Edge::Positive);
}

TEST_CASE("each duplicated instance body gets its own inferred clock") {
    // slang analyses one instance body and skips every exact duplicate of it
    // (InstanceSymbol::getCanonicalBody), while clotho lowers each instance's own
    // body. An AST-keyed inference table misses the duplicates outright, and
    // would name the analysed instance's clock signal if it did not. Two
    // instances on two different clocks pin both halves.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module sub(input bit clk, input bit a, input bit b);
  always @(posedge clk) assert property (a |=> b);
endmodule
module t;
  bit ck0, ck1, a, b;
  sub u0(ck0, a, b);
  sub u1(ck1, a, b);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 2);
    CHECK(m.signal(m.monitors[0].clock).name == "u0.clk");
    CHECK(m.signal(m.monitors[1].clock).name == "u1.clk");
}

TEST_CASE("an inferred clock clotho cannot place in the procedure is refused") {
    // slang infers a clock here -- the `@(posedge clk)` the loop blocks on -- but
    // it is not one of the events the procedure waits on, so clotho has no
    // instance-local TimingControl to resolve it to. Refused, rather than
    // substituting whatever event control happens to be at hand.
    refuses(R"(
module t;
  bit clk, a, b;
  always begin
    @(posedge clk);
    assert property (a |=> b);
  end
endmodule
)", "not one the enclosing procedure waits on");
}

TEST_CASE("an inferred clock and an explicit one lower identically") {
    // The clocking event is peeled to the same TimingControl either way, so the
    // monitor's whole shape -- not just its clock -- must be indistinguishable.
    LowerResult       inferred_r;
    const ir::Module& inferred = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  always @(posedge clk) assert property (a |=> b);
endmodule
)", inferred_r);
    LowerResult       explicit_r;
    const ir::Module& expl = lower_for_monitor(implication, explicit_r);
    REQUIRE(inferred_r.ok);
    REQUIRE(explicit_r.ok);
    REQUIRE(inferred.monitors.size() == 1);
    REQUIRE(expl.monitors.size() == 1);

    const ir::AssertionMonitor& i = inferred.monitors[0];
    const ir::AssertionMonitor& e = expl.monitors[0];
    CHECK(inferred.signal(i.clock).name == expl.signal(e.clock).name);
    CHECK(i.edge == e.edge);
    CHECK(i.kind == e.kind);
    CHECK(i.strength == e.strength);
    CHECK(i.has_trigger == e.has_trigger);
    CHECK(i.overlap == e.overlap);
    CHECK(i.depth == e.depth);
    CHECK(i.trigger.state_count == e.trigger.state_count);
    CHECK(i.obligation.state_count == e.obligation.state_count);
    CHECK(i.cubes.size() == e.cubes.size());
}

TEST_CASE("a default clocking block still refuses, ahead of any inference") {
    // The other half of 16.14.6: with no candidate event in the procedure, the
    // scope's `default clocking` supplies one (LRM 14.12) and slang hands it back
    // through the same channel as a procedural inference. Clotho cannot lower a
    // clocking block at all yet, so the member walk refuses the design before the
    // assertion is reached -- which is the right order. This pins that it is the
    // clocking block being refused and not the assertion being silently
    // mis-clocked; it flips to a positive test when clocking blocks land.
    refuses(R"(
module t;
  bit clk, a, b;
  default clocking cb @(posedge clk); endclocking
  initial assert property (a |=> b);
endmodule
)", "kind=ClockingBlock");
}

// -- Named sequences, properties and lets (LRM 16.8, 16.12) -----------------
//
// slang expands an instance eagerly, so the contract clotho has to keep is that
// instantiation is *transparent*: a named sequence or property must lower to
// exactly the monitor its hand-expanded form does. Comparing the two whole
// automata is a stronger check than any single field, and it is the one that
// catches lowering an instance at the wrong layer.

namespace {

void same_automaton(const ir::AssertionAutomaton& got, const ir::AssertionAutomaton& want) {
    CHECK(got.state_count == want.state_count);
    CHECK(got.words == want.words);
    CHECK(got.guard_of == want.guard_of);
    CHECK(got.follow == want.follow);
    CHECK(got.first == want.first);
    CHECK(got.last == want.last);
    CHECK(got.guard_states == want.guard_states);
}

// Lowers both sources and checks the two monitors are the same automaton.
void lowers_like(std::string_view named, std::string_view expanded) {
    LowerResult named_r;
    LowerResult expanded_r;
    const ir::Module& a = lower_for_monitor(named, named_r);
    const ir::Module& b = lower_for_monitor(expanded, expanded_r);
    CHECK_MESSAGE(named_r.ok, named_r.diagnostic_text());
    CHECK_MESSAGE(expanded_r.ok, expanded_r.diagnostic_text());
    REQUIRE(a.monitors.size() == 1);
    REQUIRE(b.monitors.size() == 1);

    CHECK(a.monitors[0].has_trigger == b.monitors[0].has_trigger);
    CHECK(a.monitors[0].overlap == b.monitors[0].overlap);
    CHECK(a.monitors[0].strength == b.monitors[0].strength);
    CHECK(a.monitors[0].depth == b.monitors[0].depth);
    CHECK(a.monitors[0].cubes.size() == b.monitors[0].cubes.size());
    same_automaton(a.monitors[0].trigger, b.monitors[0].trigger);
    same_automaton(a.monitors[0].obligation, b.monitors[0].obligation);
}

} // namespace

TEST_CASE("a named sequence with formal arguments lowers as if written inline") {
    // Two different actuals through the same declaration, so this fails if the
    // body were shared rather than expanded per use.
    lowers_like(R"(
module t;
  bit clk, a, b, c;
  sequence ab(x, y);
    x ##1 y;
  endsequence
  ap: assert property (@(posedge clk) ab(a, b) |-> c);
endmodule
)", R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) (a ##1 b) |-> c);
endmodule
)");
}

TEST_CASE("a named property lowers at the property layer, not the sequence one") {
    // The body is an implication, so it has to be handed to prop_implies. Routed
    // through the sequence layer instead it would reject, and a property node
    // reaching prop_sequence would trip libsva's operand-layer assertion.
    lowers_like(R"(
module t;
  bit clk, a, b;
  property p(x, y);
    x |=> y;
  endproperty
  ap: assert property (@(posedge clk) p(a, b));
endmodule
)", R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b);
endmodule
)");
}

TEST_CASE("a named sequence nests inside another named declaration") {
    lowers_like(R"(
module t;
  bit clk, a, b, c;
  sequence ab(x, y);
    x ##1 y;
  endsequence
  property leads_to(x, y, z);
    ab(x, y) |=> z;
  endproperty
  ap: assert property (@(posedge clk) leads_to(a, b, c));
endmodule
)", R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) (a ##1 b) |=> c);
endmodule
)");
}

TEST_CASE("a let expands into the boolean layer with no assertion machinery") {
    // slang expands a let call straight to the substituted Expression rather
    // than to an AssertionInstanceExpression, so a let inside an assertion is
    // already an ordinary boolean by the time the walker sees it.
    lowers_like(R"(
module t;
  bit clk, a, b, c;
  let both(x, y) = x && y;
  ap: assert property (@(posedge clk) both(a, b) |=> c);
endmodule
)", R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) (a && b) |=> c);
endmodule
)");
}

TEST_CASE("an uninstantiated sequence / property / let declaration emits nothing") {
    // A declaration is a template: it has no behavior of its own, so skipping it
    // in the module-member walk is the whole of its lowering.
    LowerResult r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  sequence unused_seq(x, y);
    x ##1 y;
  endsequence
  property unused_prop(x, y);
    unused_seq(x, y) |=> y;
  endproperty
  let unused_let(x, y) = x && y;
  initial #1 $finish;
endmodule
)", r);
    CHECK_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(m.monitors.empty());
    // No sampling shadow and no Preponed sampler either: nothing here is
    // assertion machinery, because nothing was instantiated.
    for (const ir::SignalInfo& s : m.signals()) {
        CHECK_FALSE(s.name.starts_with("sva."));
    }
    for (const ir::Process& p : m.processes()) {
        CHECK(p.activation != ir::Activation::Preponed);
        CHECK(p.activation != ir::Activation::Observed);
    }
}

TEST_CASE("a sequence with a local variable is refused") {
    // LRM 16.10 local variables are per-attempt storage, and libsva's automaton
    // is a plain state set with no data to attach a register file to. Refused at
    // the instance rather than deeper, so the message names the real cause.
    refuses(R"(
module t;
  bit clk, a, b, c;
  sequence s;
    int v;
    (a, v = 1) ##1 (b && v == 1);
  endsequence
  ap: assert property (@(posedge clk) s |=> c);
endmodule
)", "local variables in a sequence or property");
}

TEST_CASE("a recursive property is refused") {
    // LRM 16.12.4. `|=>` supplies the time advance that makes the recursion
    // legal, so slang accepts this and hands back an instance whose body is a
    // placeholder -- which is why the check is on the flag, not on the body.
    refuses(R"(
module t;
  bit clk, a;
  property p(x);
    x |=> p(x);
  endproperty
  ap: assert property (@(posedge clk) p(a));
endmodule
)", "recursive property");
}

TEST_CASE("two disable iff clauses in one assertion are refused") {
    // LRM 16.12: "Nesting of disable iff clauses, explicitly or through property
    // instantiations, is not allowed". So there is no precedence to define between
    // a clause on the assertion and one in the property it instantiates, and
    // clotho defines none -- it refuses the pair rather than picking a winner,
    // because either choice would be a reset semantics clotho invented.
    //
    // slang gets here first (diag::NestedDisableIff), which is why the needle is
    // the wording both share. clotho keeps its own guard behind that, because
    // which node became the reset is clotho's invariant and not slang's to
    // maintain.
    refuses(R"(
module t;
  bit clk, rst, halt, a, b;
  property p;
    disable iff (rst) a |=> b;
  endproperty
  ap: assert property (@(posedge clk) disable iff (halt) p);
endmodule
)", "disable iff");

    // The other half of the same rule (16.12.1): an instance used as an operand of
    // a property-building operator may not carry a clause. The reset would belong
    // to that operand alone, so hoisting it would silently widen it to the whole
    // assertion -- body_disable therefore does not descend here, and the clause
    // reaches sva::lower's DisableIff arm with nothing hoisted to match it.
    refuses(R"(
module t;
  bit clk, rst, a, b, c;
  property p;
    disable iff (rst) a |=> b;
  endproperty
  ap: assert property (@(posedge clk) p and c);
endmodule
)", "disable iff");
}

// -- Sampling (LRM 16.5, 4.4.2.1) -------------------------------------------
//
// An assertion reads sampled values, and what is sampled is the variable: one
// hidden shadow per variable, copied whole by one Preponed process. These check
// the shadow set itself, because it is what decides how much state a design pays
// for assertions and which values the monitor can possibly see.

namespace {

size_t shadow_count(const ir::Module& m) {
    size_t n = 0;
    for (const ir::SignalInfo& s : m.signals()) {
        n += s.name.starts_with("sva.shadow.") ? 1 : 0;
    }
    return n;
}

bool has_shadow(const ir::Module& m, std::string_view live) {
    const std::string want = "sva.shadow." + std::string(live);
    for (const ir::SignalInfo& s : m.signals()) {
        if (s.name == want) {
            return true;
        }
    }
    return false;
}

size_t preponed_count(const ir::Module& m) {
    size_t n = 0;
    for (const ir::Process& p : m.processes()) {
        n += p.activation == ir::Activation::Preponed ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("sampling shadows one signal per assertion variable") {
    LowerResult       r;
    // `a` is read by both the antecedent and the consequent, and NNF makes the
    // negated occurrence its own atom, so the variable reaches the shadow map
    // twice. It must still buy exactly one shadow -- the sampled thing is the
    // variable, not the atom.
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a;
  ap: assert property (@(posedge clk) a |=> !a);
endmodule
)", r);

    CHECK(shadow_count(m) == 1);
    CHECK(has_shadow(m, "a"));
    // The clock delimits cycles, it is not an operand of a boolean root, so it is
    // never sampled.
    CHECK_FALSE(has_shadow(m, "clk"));
    CHECK(preponed_count(m) == 1);
}

TEST_CASE("a shadow keeps the live variable's whole type") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk;
  logic [7:0] v;
  ap: assert property (@(posedge clk) v == 8'hA5 |=> v != 8'hA5);
endmodule
)", r);

    REQUIRE(has_shadow(m, "v"));
    const ir::SignalInfo* live   = nullptr;
    const ir::SignalInfo* shadow = nullptr;
    for (const ir::SignalInfo& s : m.signals()) {
        if (s.name == "v") {
            live = &s;
        } else if (s.name == "sva.shadow.v") {
            shadow = &s;
        }
    }
    REQUIRE(live != nullptr);
    REQUIRE(shadow != nullptr);
    // Full width, full 4-state. Narrowing the shadow to the bit the root needs
    // would evaluate the comparison at sample time instead of in Observed.
    CHECK(shadow->type == live->type);
    // Nothing drives a shadow but the sampling process: it is a variable, so it
    // neither powers up to z nor joins net resolution.
    CHECK_FALSE(shadow->is_net);
    CHECK(shadow->dir == ir::SignalInfo::Direction::Internal);
}

TEST_CASE("a disable condition is read live and buys no shadow") {
    LowerResult       r;
    // LRM 16.15: `disable iff` is deliberately not sampled, so a variable that
    // appears only there must not be shadowed.
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, rst, a, b;
  ap: assert property (@(posedge clk) disable iff (rst) a |=> b);
endmodule
)", r);

    CHECK(has_shadow(m, "a"));
    CHECK(has_shadow(m, "b"));
    CHECK_FALSE(has_shadow(m, "rst"));
    CHECK(shadow_count(m) == 2);
}

TEST_CASE("a design with no assertion pays nothing for sampling") {
    const LowerResult r = lower_text(R"(
module t;
  bit clk, a;
  always @(posedge clk) a <= !a;
endmodule
)");
    REQUIRE(r.module != nullptr);

    CHECK(shadow_count(*r.module) == 0);
    CHECK(preponed_count(*r.module) == 0);
}

TEST_CASE("the sampling process is a plain copy, with no expression in it") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk;
  logic [7:0] v, w;
  ap: assert property (@(posedge clk) v[3] |=> (v > w));
endmodule
)", r);

    REQUIRE(shadow_count(m) == 2);
    const ir::Process* p = nullptr;
    for (const ir::Process& proc : m.processes()) {
        if (proc.activation == ir::Activation::Preponed) {
            REQUIRE(p == nullptr); // one process for the whole top
            p = &proc;
        }
    }
    REQUIRE(p != nullptr);
    CHECK(p->wait_events.empty());
    CHECK_FALSE(p->self_start);

    // What is sampled is the variable, so the body is Store(shadow, Load(live))
    // and nothing else: an operator here would evaluate at sample time what LRM
    // 16.5 evaluates in Observed. `v[3]` and `v > w` contribute no bit-select and
    // no compare -- both stay in the monitor.
    size_t stores = 0;
    for (size_t i = 0; i < p->ir.inst_count(); i++) {
        const ir::Inst::Tag tag = p->ir.tag(static_cast<ir::Index>(i));
        stores += tag == ir::Inst::Tag::Store ? 1 : 0;
        CHECK((tag == ir::Inst::Tag::Store || tag == ir::Inst::Tag::Load ||
               tag == ir::Inst::Tag::Signal));
    }
    CHECK(stores == 2);
}

TEST_CASE("sampling a variable of another instance is refused") {
    // The shadow is per-instance state addressed through one scope anchor, so a
    // variable the asserting instance does not declare cannot be sampled yet.
    refuses(R"(
module sub;
  bit a;
endmodule
module t;
  bit clk;
  sub s();
  ap: assert property (@(posedge clk) s.a |=> s.a);
endmodule
)", "may only sample variables of the instance that declares it");
}

TEST_CASE("sampling a variable with no packed value is refused") {
    // The copy is one whole-signal Store, so an unpacked aggregate (LRM 16.6
    // names dynamic arrays, queues and associative arrays explicitly) would need
    // a per-leaf copy clotho does not emit.
    refuses(R"(
module t;
  bit clk;
  bit m [0:3];
  ap: assert property (@(posedge clk) m[0] |=> m[1]);
endmodule
)", "may only sample a variable with a packed value");

    refuses(R"(
module t;
  bit clk;
  string s;
  ap: assert property (@(posedge clk) (s == "x") |=> (s != "x"));
endmodule
)", "may only sample a variable with a packed value");
}

// -- Sequence repetition and combinators (LRM 16.9) --------------------------
//
// libsva ASSERTS its repetition preconditions rather than reporting them, so a
// shape that slips past the frontend aborts the compiler instead of producing a
// diagnostic. Several of the guards below are unreachable today because slang
// refuses the same shape first; they are still tested, because what must never
// happen is the operand pair reaching sva_seq_repeat, and each test records
// which layer is actually doing the refusing.

TEST_CASE("consecutive repetition lowers to one obligation state per cycle") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b[*2]);
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    const ir::AssertionMonitor& mon = m.monitors[0];

    CHECK(mon.has_trigger);
    // Glushkov gives one state per letter OCCURRENCE, and `b[*2]` is two
    // occurrences of the same letter rather than one state visited twice.
    CHECK(mon.obligation.state_count == 2);
    // Two cycles of longest match is two attempts that can be pending at once.
    CHECK(mon.depth == 2);
}

TEST_CASE("a bounded repetition range lowers, and an unbounded one does not") {
    LowerResult r;
    lower_for_monitor(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) a |=> b[*1:3] ##1 c);
endmodule
)", r);
    CHECK(r.ok);

    // `[*1:$]` in a consequent has no bounded longest match, so the number of
    // concurrent obligations is unbounded. This is sva_lower reporting, not a
    // frontend guard -- the IR is perfectly well formed.
    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b[*1:$]);
endmodule
)", "no bounded longest match");
}

TEST_CASE("sequence or lowers to the union of both branches") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) a |=> (b ##1 c) or (c ##1 b));
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    // A disjunction is the disjoint union of the two fragments, so two letters
    // per branch is four states: `or` does not merge the shared alphabet.
    CHECK(m.monitors[0].obligation.state_count == 4);
}

TEST_CASE("sequence intersect lowers over both operands") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) a |=> (b ##1 c) intersect (b[*2]));
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    // Both operands span the same two cycles, so the obligation's longest match
    // is two cycles -- intersect constrains the span, it does not extend it.
    CHECK(m.monitors[0].depth == 2);
}

TEST_CASE("goto and non-consecutive repetition lower in an antecedent") {
    // The trigger side is existential, so an unbounded match is free there.
    LowerResult r;
    lower_for_monitor(R"(
module t;
  bit clk, b, c, rst;
  ap: assert property (@(posedge clk) (rst ##1 b[->2]) |=> c);
endmodule
)", r);
    CHECK(r.ok);

    lower_for_monitor(R"(
module t;
  bit clk, b, c, rst;
  ap: assert property (@(posedge clk) (rst ##1 b[=2]) |=> c);
endmodule
)", r);
    CHECK(r.ok);
}

TEST_CASE("a repetition with a zero lower bound is refused") {
    // libsva's seqRepeat asserts `lo >= 1`: the IR has no empty match, and
    // removing one is a rewrite of whatever ENCLOSES the repetition, not of the
    // repetition itself. The LRM only bans an empty-admitting sequence in a few
    // positions, so slang passes both of these through and clotho's guard is
    // the only thing standing between them and an aborted compiler.
    refuses(R"(
module t;
  bit clk, a, c;
  ap: assert property (@(posedge clk) a[*0:2] |=> c);
endmodule
)", "zero lower bound admits the empty sequence");

    // Reached through a concatenation rather than directly as an antecedent.
    refuses(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) (a[*0:2] ##1 b) |=> c);
endmodule
)", "zero lower bound admits the empty sequence");

    // `[=0:n]` and `[->0]` are the same assertion for the other two flavors.
    refuses(R"(
module t;
  bit clk, b, c, rst;
  ap: assert property (@(posedge clk) (rst ##1 b[=0:2]) |=> c);
endmodule
)", "zero lower bound admits the empty sequence");
}

TEST_CASE("a reversed repetition range never reaches libsva") {
    // libsva's seqRepeat asserts `lo <= hi`. slang rejects the reversed range
    // while binding, so clotho's own guard is unreachable through source today;
    // this pins the fact that SOMETHING refuses it before the builder runs.
    refuses(R"(
module t;
  bit clk, a, c;
  ap: assert property (@(posedge clk) a[*3:1] |=> c);
endmodule
)", "greater than specified maximum");
}

TEST_CASE("goto repetition over a compound sequence never reaches libsva") {
    // seqRepeat asserts a seq_boolean operand for goto and non-consecutive
    // repetition: both are defined by the cycles in which the operand does NOT
    // hold, which needs its negation, and "not necessarily back to back" has no
    // reading for an operand whose own matches can overlap. slang refuses the
    // shape outright (SeqInstanceRepetition), for a parenthesized sequence...
    refuses(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) (a ##1 b)[->2] |=> c);
endmodule
)", "non-consecutive or go-to repetition");

    // ...and for a named one, which is the other way a compound operand could
    // reach sva_seq_repeat now that named sequences expand inline.
    refuses(R"(
module t;
  bit clk, a, b, c;
  sequence s;
    a ##1 b;
  endsequence
  ap: assert property (@(posedge clk) s[=2] |=> c);
endmodule
)", "non-consecutive or go-to repetition");
}

TEST_CASE("a goto repetition in a consequent is refused") {
    // Legal SystemVerilog, and a well formed IR -- but `b[->2]` has no bounded
    // longest match, so the obligations it can leave pending are unbounded.
    // sva_lower reports this one; it is not a frontend guard.
    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b[->2]);
endmodule
)", "no bounded longest match");

    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b[=2]);
endmodule
)", "no bounded longest match");
}

TEST_CASE("throughout lowers its left operand as a boolean, not a sequence") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, en, b, c;
  ap: assert property (@(posedge clk) a |=> (en throughout (b ##1 c)));
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    // `en` is conjoined into every state of the right operand's automaton
    // rather than matching alongside it, so it costs no state and no cycle:
    // the span is the two cycles of `b ##1 c` alone. Lowering it through
    // sequence() instead would have added both.
    CHECK(m.monitors[0].obligation.state_count == 2);
    CHECK(m.monitors[0].depth == 2);
}

TEST_CASE("sequence and spans to the later of its two ends") {
    // `depth` is the obligation's longest match, so an `and` over operands of
    // different lengths shows directly which end the pair takes.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b, c, d;
  ap: assert property (@(posedge clk) a |=> ((b ##1 c) and d));
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    CHECK(m.monitors[0].depth == 2);

    LowerResult       longer;
    const ir::Module& n = lower_for_monitor(R"(
module t;
  bit clk, a, b, c, d, e;
  ap: assert property (@(posedge clk) a |=> ((b ##1 c ##1 e) and d));
endmodule
)", longer);
    REQUIRE(longer.ok);
    REQUIRE(n.monitors.size() == 1);
    // Three cycles against one: the pair takes the longer side. tests/sva/
    // diff_and.sv holds the other half of this, that the trailing cycles are
    // really waited for and not merely counted.
    CHECK(n.monitors[0].depth == 3);
}

TEST_CASE("within lowers to its padded intersection") {
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, a, b, c, d, e;
  ap: assert property (@(posedge clk) a |=> ((b ##1 c) within (d ##3 e)));
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    // libsva builds `(true ##[0:$] inner ##[0:$] true) intersect outer`. The
    // padding is unbounded on both sides, so it is the intersection that bounds
    // the pair, at outer's four cycles.
    CHECK(m.monitors[0].depth == 4);
}

TEST_CASE("the left operand of throughout must be a boolean") {
    // sva_seq_throughout takes a BOOLEAN node there and asserts it rather than
    // reporting it, so a sequence must never reach the builder. slang refuses
    // every spelling itself (ThroughoutLhsInvalid), which is the diagnostic a
    // user sees; clotho's own guard behind it is unreachable through source
    // today. This pins that SOMETHING refuses each of them before a node exists.
    refuses(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) ((a ##1 b) throughout (c ##1 c)) |=> c);
endmodule
)", "must be a simple expression");

    // A repetition makes the operand a sequence too...
    refuses(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) (a[*2] throughout (b ##1 c)) |=> c);
endmodule
)", "must be a simple expression");

    // ...and so does a named sequence, which is the other way a compound
    // operand could reach the builder now that named sequences expand inline.
    refuses(R"(
module t;
  bit clk, a, b, c;
  sequence s;
    a ##1 b;
  endsequence
  ap: assert property (@(posedge clk) (s throughout (b ##1 c)) |=> c);
endmodule
)", "must be a simple expression");
}

TEST_CASE("an unbounded and in a consequent names the and/intersect asymmetry") {
    // Identical operands under the two operators, so only the operator differs.
    //
    // `and` runs to the later of its two ends, so ONE unbounded operand leaves
    // the pair unbounded and the obligation untrackable. A user told only "no
    // bounded longest match" would not guess that is the whole problem, so the
    // refusal spells the rule out.
    const LowerResult bad = lower_text(R"(
module t;
  bit clk, req, ack, done, rdy, go;
  ap: assert property (@(posedge clk) req |=> ((ack ##[1:$] done) and (rdy ##[1:2] go)));
endmodule
)");
    CHECK_FALSE(bad.ok);
    const std::string text = bad.diagnostic_text();
    CHECK(text.find("no bounded longest match") != std::string::npos);
    CHECK_MESSAGE(text.find("BOTH operands need a bounded match") != std::string::npos,
                  "the and/intersect asymmetry is unguessable, so it has to be named: ", text);

    // The other half, and the reason the message has to name it: an
    // intersection's ends COINCIDE, so the bounded operand bounds the pair and
    // the very same shape is accepted.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, req, ack, done, rdy, go;
  ap: assert property (@(posedge clk) req |=> ((ack ##[1:$] done) intersect (rdy ##[1:2] go)));
endmodule
)", r);
    REQUIRE(r.ok);
    REQUIRE(m.monitors.size() == 1);
    // Three cycles, from the bounded side alone.
    CHECK(m.monitors[0].depth == 3);

    // ...and nothing else picked up the explanation on the way past: an
    // unbounded consequent with no `and` in it keeps the plain refusal.
    const LowerResult plain = lower_text(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) a |=> b[->2]);
endmodule
)");
    CHECK_FALSE(plain.ok);
    CHECK(plain.diagnostic_text().find("BOTH operands") == std::string::npos);
}

namespace {

// JIT-run a design and capture stdout AND stderr into one stream, in the order
// they were written (mirrors program_test.cpp's helper, which needs stdout
// alone).
//
// Both are needed, interleaved: $display goes to stdout and an assertion's
// default report to stderr, and it is their ORDER that attributes a report to a
// clock tick. Both are switched to unbuffered for the duration, because a stdout
// redirected to a file is fully buffered by default and would otherwise flush
// after every report rather than between them.
std::string sva_run_capture(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    std::fflush(stderr);
    const int saved_out = dup(fileno(stdout));
    const int saved_err = dup(fileno(stderr));
    dup2(fileno(tmp), fileno(stdout));
    dup2(fileno(tmp), fileno(stderr));
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);

    ir::run_jit(*r.module);

    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved_out, fileno(stdout));
    dup2(saved_err, fileno(stderr));
    close(saved_out);
    close(saved_err);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);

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

std::string report_times(std::string_view source, std::string_view marker = "assertion failed") {
    const std::string out = sva_run_capture(source);
    std::string       times;
    std::string       tick;

    size_t pos = 0;
    while (pos < out.size()) {
        const size_t eol  = out.find('\n', pos);
        const auto   line = std::string_view(out).substr(
          pos, (eol == std::string::npos ? out.size() : eol) - pos);

        if (line.starts_with("[")) {
            const size_t close = line.find(']');
            if (close != std::string_view::npos) {
                tick = std::string(line.substr(1, close - 1));
            }
        } else if (line.find(marker) != std::string_view::npos) {
            times += times.empty() ? "" : " ";
            times += tick;
        }

        if (eol == std::string::npos) {
            break;
        }
        pos = eol + 1;
    }
    return times;
}

// How many history ring entries the module holds for `live`. Ring signals are
// named `sva.<monitor>.past.<variable>.<index>`.
size_t ring_count(const ir::Module& m, std::string_view live) {
    const std::string needle = ".past." + std::string(live) + ".";
    size_t            n      = 0;
    for (const ir::SignalInfo& s : m.signals()) {
        n += s.name.find(needle) != std::string::npos ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("history advances per clock tick, not per time step") {
    // THE case. `noise` toggles every 3 with the clock at every 5, so most time
    // steps carry no clocking edge -- and the sample taken at those steps must
    // never reach the ring.
    //
    // v is 0 before t=5, 1 from t=5, 2 from t=15. Sampling at a step captures the
    // value the previous step ended with, so the per-TICK samples are t5=0, t15=1,
    // t25=2, t35=2 and `$past(v) != v` fails only where a sample repeats its
    // predecessor: the first tick (2-state default 0 against a sample of 0) and
    // t=35 (2 against 2).
    //
    // Shift per time step instead and $past(v) at t=15 becomes the sample from
    // t=12, which is already 1, so the tick reports; likewise t=25 from t=24.
    // That mutation therefore reads `5 15 25 35`, and this is the check that
    // separates them.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit noise = 0;
  always #3 noise = ~noise;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $past(v) != v);
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 2;
    @(posedge clk);
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 35");
}

TEST_CASE("the ring is read before it is shifted, so $past is the previous tick") {
    // The off-by-one guard. Shifting ahead of the roots instead of after them
    // would make ring[0] this tick's own shadow, so `$past(v) != v` would be false
    // at every tick and the report set would be every tick rather than two of
    // them. Same trace as above without the extra time steps, so the two failure
    // modes stay distinguishable.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $past(v) != v);
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 2;
    @(posedge clk);
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 35");
}

TEST_CASE("$past(v, n) reads n ticks back") {
    // Samples per tick are t5=0, t15=1, t25=2, t35=1, t45=5, t55=5, so two ticks
    // back repeats the current sample at t=35 (1 against 1) and, at the first
    // tick, compares the 2-state default 0 against a sample of 0.
    //
    // The neighbours are deliberately different sets: reading ring[0] instead
    // would report `5 55`, and ring[2] would report `5` alone. Nothing here
    // survives an off-by-one in the slot index.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $past(v, 2) != v);
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 2;
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 5;
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 35");
}

TEST_CASE("a deep ring shifts without smearing one entry through the rest") {
    // Depth 3, because depth 2 cannot tell a correct shift from a broken one: the
    // copy loop runs a single iteration there, so ascending and descending order
    // agree. Only from three entries up does copying in the wrong direction
    // overwrite ring[1] before ring[2] reads it, which would leave every entry
    // above the first holding the same value.
    //
    // Samples are t5=0, t15=1, t25=2, t35=3, t45=1, t55=9, so three ticks back
    // repeats the current sample at t=45 (1 against 1), and at t=5 the seed of 0
    // meets a sample of 0. Copy the ring upwards instead and $past(v, 3) at t=45
    // becomes 2 rather than 1, which passes, leaving "5" alone.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $past(v, 3) != v);
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 2;
    @(posedge clk); v <= 3;
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 9;
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 45");
}

TEST_CASE("a ring is as deep as the largest $past over that variable") {
    // Depth is a compile-time constant: the largest n any use asks for, with the
    // entries shared rather than one ring per call site.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk;
  bit [3:0] v;
  bit       b;
  ap: assert property (@(posedge clk) $past(v) != v && $past(v, 3) != v && $past(b) != b);
endmodule
)", r);

    CHECK(ring_count(m, "v") == 3);
    CHECK(ring_count(m, "b") == 1);
}

TEST_CASE("$sampled buys no ring entry") {
    // $sampled is the shadow, not history, so it must not deepen a ring that
    // nothing shifts on its behalf.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk;
  bit [3:0] v;
  ap: assert property (@(posedge clk) $sampled(v) == v);
endmodule
)", r);

    CHECK(has_shadow(m, "v"));
    CHECK(ring_count(m, "v") == 0);
}

TEST_CASE("a ring entry keeps the live variable's whole type") {
    // Same rule as the shadow: a collapsed bit could answer neither $past(bus, 2)
    // nor a whole-value $stable.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk;
  logic [7:0] v;
  ap: assert property (@(posedge clk) $past(v) != v);
endmodule
)", r);

    const ir::SignalInfo* live = nullptr;
    const ir::SignalInfo* ring = nullptr;
    for (const ir::SignalInfo& s : m.signals()) {
        if (s.name == "v") {
            live = &s;
        } else if (s.name.find(".past.v.0") != std::string::npos) {
            ring = &s;
        }
    }
    REQUIRE(live != nullptr);
    REQUIRE(ring != nullptr);
    CHECK(ring->type == live->type);
}

TEST_CASE("$stable and $changed compare the whole sampled value") {
    // Not the LSB: v changes 4'b0001 -> 4'b1001 between the second and third
    // ticks, which only a whole-value comparison sees.
    //
    // Samples are t5=0, t15=1, t25=9, t35=9. $changed therefore holds at t=15 and
    // t=25 and not at t=5 (default 0 against 0) or t=35, so asserting $changed
    // reports at 5 and 35.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $changed(v));
  initial begin
    @(posedge clk); v <= 4'b0001;
    @(posedge clk); v <= 4'b1001;
    @(posedge clk);
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 35");

    // $stable is the exact complement, so the same trace inverts the report set.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $stable(v));
  initial begin
    @(posedge clk); v <= 4'b0001;
    @(posedge clk); v <= 4'b1001;
    @(posedge clk);
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "15 25");
}

TEST_CASE("$rose and $fell read the LSB, not the whole value") {
    // v goes 0 -> 4'b0010 -> 4'b0011 -> 4'b0010. Bit 0 therefore rises once, at
    // the tick that samples 4'b0011, even though the value changes at every tick.
    //
    // Samples: t5=0, t15=2, t25=3, t35=2. $rose holds only at t=25, so asserting
    // it reports at 5, 15 and 35.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $rose(v));
  initial begin
    @(posedge clk); v <= 4'b0010;
    @(posedge clk); v <= 4'b0011;
    @(posedge clk); v <= 4'b0010;
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 15 35");

    // $fell on the same trace holds only where bit 0 goes back down, at t=35.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $fell(v));
  initial begin
    @(posedge clk); v <= 4'b0010;
    @(posedge clk); v <= 4'b0011;
    @(posedge clk); v <= 4'b0010;
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 15 25");
}

TEST_CASE("a transition out of x is an edge, per the 4-state edge order") {
    // LRM 16.9.3 puts $rose on the same 0 < x/z < 1 order the simulator uses for
    // @(posedge), so x -> 1 IS a rise and 1 -> x is not. v is 4-state and starts
    // at x, so the tick that samples 1 rises out of the unknown.
    //
    // Samples: t5=x, t15=1, t25=1. $rose holds only at t=15 -- t=5 compares the X
    // default against x, which is no movement at all.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  logic v;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $rose(v));
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk);
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 25");
}

TEST_CASE("$sampled is this tick's value and never history") {
    // $sampled(v) == v is a tautology inside an assertion, because both sides are
    // the same shadow. It reports at every tick if $sampled ever resolves to a
    // ring entry, and at none if it stays the shadow.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $sampled(v) == v);
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 2;
    @(posedge clk); $finish;
  end
endmodule
)").empty());
}

TEST_CASE("history keeps advancing while the assertion is disabled") {
    // LRM 16.9.3 counts ticks on which the clocking event occurred, and a
    // `disable iff` does not stop the clock. The ring is therefore gated on the
    // edge alone, exactly like the monitor's own clkprev.
    //
    // Samples are t5=0, t15=1, t25=2, t35=2, and rst is live high only for the
    // t=25 tick. With the ring shifting through the disabled tick, $past at t=35
    // is the t=25 sample of 2, so `$past(v) != v` is false and t=35 reports.
    // Freeze the ring while disabled instead and $past at t=35 would still be the
    // t=15 sample of 1, which differs from 2, so the t=35 report would disappear
    // and this would read "5" alone.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  bit rst = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) disable iff (rst) $past(v) != v);
  initial begin
    @(posedge clk);
    v <= 1;
    @(posedge clk);
    v <= 2;
    @(posedge clk); rst <= 1;
    @(posedge clk); rst <= 0;
    @(posedge clk); $finish;
  end
endmodule
)") == "5 35");
}

TEST_CASE("a ring entry is seeded with the variable's time-zero value") {
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  logic [3:0] v = 4'd7;
  initial #2 v = 4'd3;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $past(v, 2) == 4'd7);
  initial begin
    @(posedge clk); v <= 4'd1;
    @(posedge clk); v <= 4'd2;
    @(posedge clk);
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "25 35");
}

TEST_CASE("a gating expression on $past skips the ticks it does not hold on") {
    // LRM 16.9.3 reads $past(v, n, g) at "the kth strictly prior time step in
    // which the event ev iff g occurred", so the gate decides which ticks the
    // history counts rather than which value it hands back. The gate is sampled
    // like any other assertion boolean; only the `disable iff` condition is not.
    //
    // Samples are t5: v=0 g=1, t15: v=1 g=1, t25: v=2 g=1, t35: v=3 g=0,
    // t45: v=2 g=1. The gate is low for the t=35 tick alone, so the ring still
    // holds the t=25 sample of 2 when t=45 reads it.
    //
    // `$past != v` therefore fails at t=45 (2 against 2), on top of the first
    // tick, where the seed of 0 meets a sample of 0. Drop the gate on the floor
    // and the ring holds the t=35 sample of 3 instead, which passes -- so the
    // t=45 report is exactly the gate being honoured.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  bit       g = 1;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $past(v, 1, g) != v);
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 2;
    @(posedge clk); v <= 3; g <= 0;
    @(posedge clk); v <= 2; g <= 1;
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5 45");

    // The ungated twin on the identical trace, which is what makes the line above
    // a measurement rather than an assertion about itself.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit [3:0] v = 0;
  bit       g = 1;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) $past(v) != v);
  initial begin
    @(posedge clk); v <= 1;
    @(posedge clk); v <= 2;
    @(posedge clk); v <= 3; g <= 0;
    @(posedge clk); v <= 2; g <= 1;
    @(posedge clk);
    @(posedge clk); $finish;
  end
endmodule
)") == "5");
}

TEST_CASE("a gated $past gets a ring of its own, at its own depth") {
    // Rings are keyed by (variable, gate) and not by the variable alone: the two
    // advance on different tick sets, so one ring could answer at most one of
    // them. Depth is still the largest n asked of EACH ring -- two entries gated,
    // one ungated -- so a gate costs a second ring and never a deeper one.
    LowerResult       r;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk, g;
  bit [3:0] v;
  ap: assert property (@(posedge clk) $past(v, 2, g) != v && $past(v) != v);
endmodule
)", r);

    CHECK(ring_count(m, "v") == 3);

    size_t gated = 0;
    for (const ir::SignalInfo& s : m.signals()) {
        gated += s.name.find(".past.v.gate") != std::string::npos ? 1 : 0;
    }
    CHECK(gated == 2);
}

// -- Sampled value function refusals ----------------------------------------

TEST_CASE("a non-constant tick count on $past is refused") {
    // The ring is sized at compile time, so the count has to be constant. slang
    // binds the argument in a constant context and so refuses this one before
    // lowering sees it; clotho keeps its own guard behind that, because the ring
    // depth is clotho's invariant and not slang's to maintain.
    refuses(R"(
module t;
  bit clk, a, b;
  int n;
  ap: assert property (@(posedge clk) $past(a, n) |=> b);
endmodule
)", "non-constant");
}

TEST_CASE("a tick count below one on $past is refused") {
    refuses(R"(
module t;
  bit clk, a, b;
  ap: assert property (@(posedge clk) $past(a, 0) |=> b);
endmodule
)", "greater than or equal to 1");
}

TEST_CASE("an explicit clocking argument on a sampled value function is refused") {
    // A clocking argument gives the function its own tick stream, independent of
    // the assertion's: a second ring shifted by a second edge.
    refuses(R"(
module t;
  bit clk, clk2, a, b;
  ap: assert property (@(posedge clk) $rose(a, @(posedge clk2)) |=> b);
endmodule
)", "explicit clocking argument");

    refuses(R"(
module t;
  bit clk, clk2, a, b;
  ap: assert property (@(posedge clk) $past(a, 1, , @(posedge clk2)) |=> b);
endmodule
)", "explicit clocking argument");
}

TEST_CASE("a sampled value function over an expression is refused") {
    // The shadow and the ring are both keyed by variable (LRM 16.6 captures
    // operands, not expressions), so there is nothing to hang an expression's
    // history on.
    refuses(R"(
module t;
  bit clk, a, b, c;
  ap: assert property (@(posedge clk) $rose(a && b) |=> c);
endmodule
)", "plain variable reference");
}

TEST_CASE("a sampled value function outside an assertion is refused") {
    // Legal in procedural code per LRM 16.9.3, but nothing samples there: no
    // clocking event means no tick for history to advance on.
    refuses(R"(
module t;
  bit clk, a;
  always @(posedge clk) if ($rose(a)) $display("edge");
endmodule
)", "only supported inside a concurrent assertion expression");
}

TEST_CASE("a sampled value function in a disable iff condition is refused") {
    // LRM 16.15 evaluates the disable condition from LIVE values, so there is no
    // sampled value underneath it for these to be built from.
    refuses(R"(
module t;
  bit clk, a, b, rst;
  ap: assert property (@(posedge clk) disable iff ($rose(rst)) a |=> b);
endmodule
)", "disable iff");
}

// -- A disable iff declared in a named property (LRM 16.12) ------------------
//
// The clause sits at the top of a property_spec, and a property declaration's
// body IS one, so `property p; disable iff (rst) ...; endproperty` carries a
// reset that belongs to every assertion instantiating p. lower_concurrent_assertion
// lifts it (body_disable) and leaves the node standing for sva::lower to step
// over. These run the monitor, because the observable is whether the reset
// actually suppresses -- the structural half is the reset-root test at the top of
// this file, and the nesting refusals are with the other refusals above.

TEST_CASE("a disable iff in a named property suppresses the assertion") {
    // a is sampled high at t=15 alone, so `a |=> b` opens one attempt whose
    // obligation is checked at t=25 against a b that never rises. rst is driven
    // with a nonblocking assignment at t=25, which commits in NBA and so is
    // live-high when the monitor runs in Observed at that same tick -- LRM 16.15
    // reads the disable condition live rather than sampled.
    //
    // The control first: the identical trace with no clause at all, so the silence
    // below is the reset working and not the trace failing to fail.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, rst = 0;
  always @(posedge clk) $display("[%0t]", $time);
  property p;
    a |=> b;
  endproperty
  ap: assert property (@(posedge clk) p);
  initial begin
    @(posedge clk); a <= 1;
    @(posedge clk); a <= 0;
    @(posedge clk); rst <= 1;
    @(posedge clk); rst <= 0;
    @(posedge clk); $finish;
  end
endmodule
)") == "25");

    // Same trace, same property, plus the clause the declaration now carries.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, rst = 0;
  always @(posedge clk) $display("[%0t]", $time);
  property p;
    disable iff (rst) a |=> b;
  endproperty
  ap: assert property (@(posedge clk) p);
  initial begin
    @(posedge clk); a <= 1;
    @(posedge clk); a <= 0;
    @(posedge clk); rst <= 1;
    @(posedge clk); rst <= 0;
    @(posedge clk); $finish;
  end
endmodule
)").empty());

    // And with the clock inside the declaration as well. LRM 16.12's property_spec
    // puts the clocking event ABOVE the clause, so this is the shape with a
    // Clocking wrapper between the instantiated body and the reset -- the one step
    // body_disable takes that body_clock does not need.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, rst = 0;
  always @(posedge clk) $display("[%0t]", $time);
  property p;
    @(posedge clk) disable iff (rst) a |=> b;
  endproperty
  ap: assert property (p);
  initial begin
    @(posedge clk); a <= 1;
    @(posedge clk); a <= 0;
    @(posedge clk); rst <= 1;
    @(posedge clk); rst <= 0;
    @(posedge clk); $finish;
  end
endmodule
)").empty());
}

// -- The bounded property operators (LRM 16.12) ------------------------------
//
// `nexttime`, bounded `always` / `eventually`, `#-#` / `#=#`, property-level
// `and` / `or`, and the `if` / `case` guarded selection forms. The temporal
// semantics are libsva's and are checked differentially in tests/sva/diff_*.sv;
// what these pin is the wiring -- which builder each spelling reaches, which
// range it passes, and which strength it forces -- plus that every shape still
// out of reach is refused rather than quietly mislowered.

namespace {

// The single monitor in a lowered module, for the shape checks below.
const ir::AssertionMonitor& only_monitor(const ir::Module& m) {
    REQUIRE(m.monitors.size() == 1);
    return m.monitors[0];
}

// One assertion body, wrapped in the smallest module that gives it a clock.
std::string one_assertion(std::string_view decls, std::string_view body) {
    return std::string("module t;\n  bit clk;\n  ") + std::string(decls) +
           "\n  ap: assert property (@(posedge clk) " + std::string(body) + ");\nendmodule\n";
}

} // namespace

TEST_CASE("nexttime[n] shifts its operand by exactly n cycles") {
    // `nexttime[n] p` is `##n p` at the property layer, so the obligation grows one
    // filler state per cycle skipped ahead of the operand's own. n = 1 and n = 2
    // differ by exactly that one state, which is what says the range reached
    // sva_prop_shift rather than being rounded to a constant.
    LowerResult r1;
    const uint32_t one =
        only_monitor(lower_for_monitor(one_assertion("bit a;", "nexttime [1] a"), r1))
            .obligation.state_count;
    REQUIRE(r1.ok);

    LowerResult r2;
    const uint32_t two =
        only_monitor(lower_for_monitor(one_assertion("bit a;", "nexttime [2] a"), r2))
            .obligation.state_count;
    REQUIRE(r2.ok);

    CHECK(two == one + 1);
}

TEST_CASE("a bare nexttime is nexttime[1] and not nexttime[0]") {
    // LRM 16.12.10: the unranged form advances one cycle. Reading the absent range
    // as zero would make it the operand itself, which is the one wrong answer that
    // still lowers.
    LowerResult bare;
    const ir::AssertionMonitor& b =
        only_monitor(lower_for_monitor(one_assertion("bit a;", "nexttime a"), bare));
    REQUIRE(bare.ok);

    LowerResult ranged;
    const ir::AssertionMonitor& one =
        only_monitor(lower_for_monitor(one_assertion("bit a;", "nexttime [1] a"), ranged));
    REQUIRE(ranged.ok);

    CHECK(b.obligation.state_count == one.obligation.state_count);
    CHECK(b.depth == one.depth);
    // And not the bare operand, which would be a single state.
    CHECK(b.obligation.state_count > 1);
}

TEST_CASE("always [m:n] reads its range conjunctively and eventually disjunctively") {
    // The same range under the two operators: `always` obliges the operand at EVERY
    // offset and `eventually` at ONE of them, so only the conjunctive form pays for
    // the offsets whose copies of the operand are live at once. With a body whose
    // match length varies the two separate sharply -- libsva's own measurement --
    // and what that pins here is that `always` reached SVA_SHIFT_EVERY.
    LowerResult ra;
    const uint32_t every =
        only_monitor(
            lower_for_monitor(one_assertion("bit a, b;", "always [1:3] (a ##[1:2] b)"), ra))
            .obligation.state_count;
    REQUIRE(ra.ok);

    LowerResult re;
    const uint32_t some =
        only_monitor(
            lower_for_monitor(one_assertion("bit a, b;", "eventually [1:3] (a ##[1:2] b)"), re))
            .obligation.state_count;
    REQUIRE(re.ok);

    CHECK(every > some);
}

TEST_CASE("the strong property operators force a strong subtree and the weak ones do not") {
    // LRM 16.12.15: the `s_` forms require the clock to tick enough times, which
    // libsva encodes as the strength of the prop_seq leaf. That is the whole
    // observable difference between diff_strongprop.sv and diff_nexttime.sv, and it
    // is set by the operator's own spelling -- `strong`/`weak` wrap sequences, not
    // properties, so nothing above it can override it.
    struct Case {
        std::string_view op;
        ir::AssertionStrength want;
    };
    for (const Case c : { Case{ "nexttime [1]", ir::AssertionStrength::Weak },
                          Case{ "s_nexttime [1]", ir::AssertionStrength::Strong },
                          Case{ "always [1:2]", ir::AssertionStrength::Weak },
                          Case{ "s_always [1:2]", ir::AssertionStrength::Strong },
                          Case{ "eventually [1:2]", ir::AssertionStrength::Weak },
                          Case{ "s_eventually [1:2]", ir::AssertionStrength::Strong } }) {
        LowerResult r;
        const ir::Module& m =
            lower_for_monitor(one_assertion("bit a;", std::string(c.op) + " a"), r);
        CHECK_MESSAGE(r.ok, c.op);
        if (r.ok) {
            CHECK_MESSAGE(only_monitor(m).strength == c.want, c.op);
        }
    }
}

TEST_CASE("a followed-by never becomes a trigger, unlike the implication it mirrors") {
    // LRM 16.12.9 defines `s #-# p` as `not (s |-> not p)`. Negating the
    // implication turns its universal over antecedent matches into an existential,
    // so the antecedent joins the OBLIGATION instead of becoming a trigger. That is
    // the structural difference from `|->`, whose antecedent does.
    LowerResult fb;
    const ir::AssertionMonitor& followed =
        only_monitor(lower_for_monitor(one_assertion("bit a, b;", "a #-# b"), fb));
    REQUIRE(fb.ok);
    CHECK_FALSE(followed.has_trigger);

    LowerResult impl;
    const ir::AssertionMonitor& implies =
        only_monitor(lower_for_monitor(one_assertion("bit a, b;", "a |-> b"), impl));
    REQUIRE(impl.ok);
    CHECK(implies.has_trigger);
}

TEST_CASE("the non-overlapping followed-by starts its consequent a cycle later") {
    // `#=#` against `#-#`: one more cycle between the antecedent's match and the
    // consequent, which is one more state in the obligation.
    LowerResult ro;
    const uint32_t overlap =
        only_monitor(lower_for_monitor(one_assertion("bit a, b;", "a #-# b"), ro))
            .obligation.state_count;
    REQUIRE(ro.ok);

    LowerResult rn;
    const uint32_t nonoverlap =
        only_monitor(lower_for_monitor(one_assertion("bit a, b;", "a #=# b"), rn))
            .obligation.state_count;
    REQUIRE(rn.ok);

    CHECK(nonoverlap == overlap + 1);
}

TEST_CASE("property-level and/or is reached only when an operand is a property") {
    // LRM 16.9 and 16.12 spell `and`/`or` with the same token and slang builds one
    // node kind for both, so the operands decide the layer, not the operator. Two
    // sequences must still take the sequence-layer builder; a property operand on
    // either side switches to sva_prop_junction.
    LowerResult seq;
    const ir::Module& sm = lower_for_monitor(
        one_assertion("bit a, b, c, d;", "(a ##1 b) and (c ##1 d)"), seq);
    REQUIRE(seq.ok);
    CHECK_FALSE(only_monitor(sm).has_trigger);

    LowerResult prop;
    const ir::Module& pm =
        lower_for_monitor(one_assertion("bit a, b;", "(nexttime [1] a) and b"), prop);
    REQUIRE(prop.ok);
    CHECK_FALSE(only_monitor(pm).has_trigger);

    LowerResult disj;
    lower_for_monitor(one_assertion("bit a, b;", "(nexttime [1] a) or b"), disj);
    CHECK(disj.ok);
}

TEST_CASE("an if property desugars to a disjunction of followed-bys, not of implications") {
    // The distinction that makes the desugaring correct: a followed-by whose
    // antecedent never matches FAILS, so the untaken branch contributes nothing and
    // the taken one alone decides the verdict. With implications there, the untaken
    // branch would hold vacuously and the disjunction would always pass -- a
    // monitor that can never report. diff_propif.sv pins that behaviourally; this
    // pins that the shape carries no trigger, which a disjunction of implications
    // could not manage either.
    LowerResult r;
    const ir::Module& m =
        lower_for_monitor(one_assertion("bit c, a, b;", "if (c) a else b"), r);
    REQUIRE(r.ok);
    CHECK_FALSE(only_monitor(m).has_trigger);
}

TEST_CASE("an if property with no else holds when the condition is false") {
    // LRM 16.12.16 makes the missing `else` the TRUE property rather than an
    // absence, so the form lowers with one arm written and must not become a
    // monitor that fails whenever the condition is low. diff_propif.sv's `ifn`
    // holds the behavioural half.
    LowerResult r;
    lower_for_monitor(one_assertion("bit c, a;", "if (c) a"), r);
    CHECK(r.ok);
}

TEST_CASE("a case property compares against each item label and honours the default") {
    // LRM 16.12.17. The comparison has no Expression of its own in the AST -- slang
    // binds the case expression and every label separately -- so each guard is an
    // atom carrying BOTH halves, which is the one atom shape with two expressions.
    LowerResult plain;
    lower_for_monitor(
        one_assertion("bit x, y; bit [1:0] sel;", "case (sel) 2'd0: x; 2'd1: y; endcase"),
        plain);
    CHECK(plain.ok);

    LowerResult defaulted;
    lower_for_monitor(one_assertion("bit x, y; bit [1:0] sel;",
                                    "case (sel) 2'd0: x; 2'd1: y; default: 1'b0; endcase"),
                      defaulted);
    CHECK(defaulted.ok);

    // Every guard is an atom over (sel, label) in both polarities, so a two-item
    // case has strictly more atoms than its two arms.
    if (plain.ok) {
        CHECK(only_monitor(*plain.module).cubes.size() > 2);
    }
}

TEST_CASE("a case property item with several labels matches any of them") {
    // `2'd0, 2'd1: x;` is one arm guarded by a disjunction of two comparisons, and
    // its miss is the conjunction of the two negated ones.
    LowerResult r;
    lower_for_monitor(one_assertion("bit x, y; bit [1:0] sel;",
                                    "case (sel) 2'd0, 2'd1: x; default: y; endcase"),
                      r);
    CHECK(r.ok);
}

// -- The refusals the property layer keeps ----------------------------------

TEST_CASE("an unbounded always is refused, naming the operator") {
    // Phase 3 work: the obligation has no bounded length, so the number of attempts
    // pending at once is unbounded and no fixed pool tracks them. libsva refuses it
    // too, but only from sva_lower and with a message about the obligation; clotho
    // names the operator the user wrote.
    refuses(one_assertion("bit a;", "always a"), "an unbounded `always`");
}

TEST_CASE("an unbounded s_eventually is refused, naming the operator") {
    refuses(one_assertion("bit a;", "s_eventually a"), "an unbounded `eventually`");
}

TEST_CASE("a property range with an open upper bound is refused") {
    // `always [2:$]` is the unbounded form written as a range, so it lands in the
    // same refusal rather than reaching sva_prop_shift with SVA_UNBOUNDED.
    refuses(one_assertion("bit a;", "always [2:$] a"), "unbounded");
}

TEST_CASE("the not property operator is refused") {
    // Phase 4: a complement needs the operand determinised and it swaps the
    // weak/strong disposition.
    refuses(one_assertion("bit a;", "not a"), "`not` property operator");
}

TEST_CASE("the implies and iff property operators are refused") {
    // Both reduce to `not` plus `or`, so they land with `not` in phase 4. `implies`
    // here is the property operator of LRM 16.12.6 and not `|->`.
    refuses(one_assertion("bit a, b;", "a implies b"), "`implies` and `iff`");
    refuses(one_assertion("bit a, b;", "a iff b"), "`implies` and `iff`");
}

TEST_CASE("the until family is refused as an unbounded obligation") {
    for (const std::string_view op : { "until", "s_until", "until_with", "s_until_with" }) {
        const LowerResult r =
            lower_text(one_assertion("bit a, b;", std::string("a ") + std::string(op) + " b"));
        CHECK_FALSE_MESSAGE(r.ok, op);
        CHECK_MESSAGE(r.diagnostic_text().find("`until`") != std::string::npos,
                      r.diagnostic_text());
    }
}

TEST_CASE("a junction of operands with different strength is refused") {
    // libsva reports SVA_ERROR_MIXED_STRENGTH: the pair is pending until both sides
    // resolve, and one weak with one strong side has no single end-of-trace
    // disposition. clotho checks first so the message names the operator.
    refuses(one_assertion("bit a, b, c;", "strong(a ##1 b) and weak(c ##1 a)"),
            "different strength");
}

TEST_CASE("a junction over an implication is refused, naming the operand") {
    // A monitor has one trigger and a junction keeps neither side's, so an operand
    // that raises an obligation of its own has nowhere to put its antecedent.
    refuses(one_assertion("bit a, b, c;", "(a |=> b) and (nexttime [1] c)"),
            "an operand of a property `and`/`or` is an implication");
}

TEST_CASE("a followed-by whose consequent is an implication is refused") {
    // The antecedent is fused onto the consequent's automaton, so the consequent's
    // states do not survive as a block and a second trigger has nowhere to go.
    refuses(one_assertion("bit a, b, c;", "a #-# (b |=> c)"), "consequent of a followed-by");
}

TEST_CASE("a ranged eventually over an implication is refused but a ranged always is not") {
    // A shift over an implication moves onto the ANTECEDENT, and a DISJUNCTIVE range
    // does not survive that move: each disjunct would hold vacuously on its own and
    // one trigger cannot say so. The conjunctive `always` form does survive it, so
    // that one must still lower -- which is what keeps this from being a blanket
    // refusal of shifts over implications.
    refuses(one_assertion("bit a, b;", "eventually [1:2] (a |=> b)"), "over an implication");

    LowerResult ok;
    lower_for_monitor(one_assertion("bit a, b;", "always [1:2] (a |=> b)"), ok);
    CHECK(ok.ok);

    // A single-offset shift is not a range at all, so it survives too.
    LowerResult single;
    lower_for_monitor(one_assertion("bit a, b;", "nexttime [2] (a |=> b)"), single);
    CHECK(single.ok);
}

TEST_CASE("a branch of an if or case property that is an implication is refused") {
    refuses(one_assertion("bit c, a, b;", "if (c) (a |=> b)"), "branch of an `if` or `case`");
    refuses(one_assertion("bit a, b; bit [1:0] sel;",
                          "case (sel) 2'd0: (a |=> b); default: a; endcase"),
            "branch of an `if` or `case`");
}

TEST_CASE("all four abort operators lower, carrying effect and sampling") {
    struct Case {
        std::string_view         op;
        ir::AssertionAbortEffect effect;
        bool                     sampled;
    };
    for (const Case& c : { Case{ "accept_on", ir::AssertionAbortEffect::Accept, false },
                           Case{ "reject_on", ir::AssertionAbortEffect::Reject, false },
                           Case{ "sync_accept_on", ir::AssertionAbortEffect::Accept, true },
                           Case{ "sync_reject_on", ir::AssertionAbortEffect::Reject, true } }) {
        LowerResult       r;
        const ir::Module& m = lower_for_monitor(
          one_assertion("bit a, b, c;", std::string(c.op) + " (c) (a |=> b)"), r);
        REQUIRE_MESSAGE(r.ok, c.op);

        const ir::AssertionMonitor& mon = only_monitor(m);
        REQUIRE_MESSAGE(mon.aborts.size() == 1, c.op);
        CHECK_MESSAGE(mon.aborts[0].effect == c.effect, c.op);
        // The `sync_` pair reads the Preponed sample; the plain pair is evaluated
        // at the granularity of the simulation time step and reads live, which is
        // the rule `disable iff` already follows.
        CHECK_MESSAGE(mon.aborts[0].sampled == c.sampled, c.op);
        // Above the implication, so the scope reaches the antecedent, and it
        // settles the whole attempt rather than clearing part of it.
        CHECK_MESSAGE(mon.aborts[0].covers_trigger, c.op);
        CHECK_MESSAGE(mon.aborts[0].resolves_attempt, c.op);
    }
}

TEST_CASE("an abort below an implication does not cover the trigger") {
    // The distinction the whole construction turns on, and the reason clotho must
    // not rewrite one shape into the other: above the implication the abort covers
    // the attempt's own cycle, below it the abort only arms once the consequent
    // starts. Different properties, so the flag has to separate them.
    LowerResult                 above;
    const ir::AssertionMonitor& hi = only_monitor(
      lower_for_monitor(one_assertion("bit a, b, c;", "accept_on (c) (a |=> b)"), above));
    REQUIRE(above.ok);
    REQUIRE(hi.aborts.size() == 1);
    CHECK(hi.aborts[0].covers_trigger);

    LowerResult                 below;
    const ir::AssertionMonitor& lo = only_monitor(
      lower_for_monitor(one_assertion("bit a, b, c;", "a |=> accept_on (c) b"), below));
    REQUIRE(below.ok);
    REQUIRE(lo.aborts.size() == 1);
    CHECK_FALSE(lo.aborts[0].covers_trigger);
}

TEST_CASE("the monitor reads a plain abort condition live and a sync one sampled") {
    LowerResult       async;
    const ir::Module& am = lower_for_monitor(
      one_assertion("bit a, b, c;", "accept_on (c) (a |=> b)"), async);
    REQUIRE(async.ok);

    const ir::Process& ap = monitor_process(am);
    CHECK(touches(am, ap, "sva.shadow.a"));
    // LRM 16.12.7 puts the plain forms on `disable iff`'s footing, so the
    // condition is read live and pays for no shadow. The latch beside it is what
    // lets a pulse between two ticks still be seen.
    CHECK(touches(am, ap, "c"));
    CHECK_FALSE(touches(am, ap, "sva.shadow.c"));
    CHECK(find_signal(am, "sva.0.abrt0") != nullptr);

    LowerResult       sync;
    const ir::Module& sm = lower_for_monitor(
      one_assertion("bit a, b, c;", "sync_accept_on (c) (a |=> b)"), sync);
    REQUIRE(sync.ok);

    const ir::Process& sp = monitor_process(sm);
    CHECK(touches(sm, sp, "sva.shadow.c"));
    // Nothing to remember between ticks, so no latch.
    CHECK(find_signal(sm, "sva.0.abrt0") == nullptr);
}

TEST_CASE("an accept discharges an attempt where a reset abandons it") {
    // The distinction `disable iff` does not draw, and the reason an abort needs a
    // table of its own rather than reusing the reset root. Same trace, same
    // condition, same underlying property, and the pending attempt is resolved in
    // both -- but an accept resolves it to a PASS an action block sees, while a
    // reset leaves no verdict at all.
    //
    // `c` rises strictly after tick 1 and is still high at tick 2, so the attempt
    // tick 1's antecedent match seeds into tick 2 is what both wrappers act on.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, c = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ac: assert property (@(posedge clk) accept_on (c) (a |=> b)) $display("ACCEPT-PASS");
  rs: assert property (@(posedge clk) disable iff (c) a |=> b) $display("RESET-PASS");
  initial begin
    @(posedge clk);            // cyc0
    a <= 1;
    @(posedge clk);            // cyc1: a high, seeds an obligation into cyc2
    a <= 0;
    @(posedge clk);            // cyc2: b low, so the attempt would fail here
    @(posedge clk);
    $finish;
  end
  initial begin
    #22 c = 1;                 // after tick 1 (15), before tick 2 (25)
    #10 c = 0;                 // t=32
  end
endmodule
)");
    CHECK(out.find("ACCEPT-PASS") != std::string::npos);
    CHECK(out.find("RESET-PASS") == std::string::npos);
    // Neither reports: the accept discharged the attempt and the reset threw it
    // away, so the failure `b` would otherwise have caused is gone from both. That
    // is what makes the pass action the only thing separating them.
    CHECK(out.find("assertion failed") == std::string::npos);
}

TEST_CASE("a reject fails a covered attempt that would otherwise have passed") {
    // The mask path: the attempt is already seeded when the condition fires. `b` is
    // high at tick 2, so the attempt matches there and an unaborted monitor reports
    // nothing at all -- the reject turns that pass into a failure, which is the only
    // way to show the operator doing something an ordinary failure could not.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 1, c = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) reject_on (c) (a |=> b));
  initial begin
    @(posedge clk);            // cyc0
    a <= 1;
    @(posedge clk);            // cyc1: a high, seeds into cyc2
    a <= 0;
    @(posedge clk);            // cyc2: b high, so this attempt matches -- but c is high
    @(posedge clk);
    $finish;
  end
  initial begin
    #22 c = 1;                 // after tick 1 (15), before tick 2 (25)
    #6  c = 0;                 // t=28
  end
endmodule
)") == "25");
}

TEST_CASE("an abort covering a trigger resolves the attempt in its own start cycle") {
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 1, c = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) reject_on (c) (a |=> b));
  initial begin
    @(posedge clk);            // cyc0
    a <= 1;
    @(posedge clk);            // cyc1: a high AND c high, so it is rejected here
    a <= 0;
    @(posedge clk);            // cyc2: b high, so it would otherwise have passed
    @(posedge clk);
    $finish;
  end
  initial begin
    #12 c = 1;                 // between tick 0 (5) and tick 1 (15)
    #6  c = 0;                 // t=18
  end
endmodule
)") == "15");
}

TEST_CASE("only the synchronous abort forms miss a pulse between two ticks") {
    // The async/sync split, and the one place the two accept forms differ. `c`
    // pulses strictly between ticks 1 and 2, so BOTH ticks sample it low: the
    // synchronous form cannot see it and the failure at tick 2 stands, while the
    // asynchronous form is evaluated at every simulation time step (LRM 16.12.7)
    // and discharges its attempt.
    //
    // One report, from `sa` alone. Sample the plain form too and both report,
    // giving `25 25`; read the `sync_` form live and neither does.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, c = 0;
  always @(posedge clk) $display("[%0t]", $time);
  aa: assert property (@(posedge clk) accept_on      (c) (a |=> b));
  sa: assert property (@(posedge clk) sync_accept_on (c) (a |=> b));
  initial begin
    @(posedge clk);            // cyc0
    a <= 1;
    @(posedge clk);            // cyc1: a high, seeds into cyc2
    a <= 0;
    @(posedge clk);            // cyc2: b low, so the attempt fails unless discharged
    @(posedge clk);
    $finish;
  end
  initial begin
    #18 c = 1;                 // strictly between tick 1 (15) and tick 2 (25)
    #4  c = 0;                 // t=22
  end
endmodule
)") == "25");
}

TEST_CASE("an abort over an implication with a multi-cycle antecedent is refused") {
    // The residue of abort-above-an-implication support, and it stays loud rather
    // than under-reporting. With a one-cycle antecedent, an antecedent match ending
    // this cycle is exactly this cycle's one attempt. With a longer one, several
    // attempts can be part-way through the antecedent when the condition fires;
    // each owes its own verdict, and the trigger automaton is their union rather
    // than a per-attempt ring, so the count cannot be recovered.
    refuses(one_assertion("bit a, b, c, d;", "accept_on (c) ((a ##1 d) |=> b)"),
            "more than one cycle");
    refuses(one_assertion("bit a, b, c, d;", "reject_on (c) ((a ##1 d) |=> b)"),
            "more than one cycle");

    // A one-cycle antecedent is exact, and stays supported.
    LowerResult ok;
    lower_for_monitor(one_assertion("bit a, b, c;", "accept_on (c) (a |=> b)"), ok);
    CHECK(ok.ok);
}

TEST_CASE("where two aborts fire on one attempt, the outermost wins") {
    // LRM 16.12.14: the outer accept makes the overall evaluation TRUE, whatever
    // the inner reject would have said. Outermost is LAST in the monitor's abort
    // list, because lowering appends outward, so the step scans that list
    // backwards -- scanning it forwards lets the innermost take the attempt and
    // turns this pass into a failure. libsva had exactly that bug in both its own
    // step and its reference backend; this is the third implementation of the
    // rule, so it gets its own check rather than relying on theirs.
    //
    // Both aborts sit BELOW the implication, so this is the mask path: one
    // seeded attempt, two aborts armed on it. `b` is high, so the attempt matches
    // on its own and every report below is the aborts' doing.
    const auto reports = [](std::string_view drive) {
        return report_times(std::string(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 1, x = 0, y = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) a |=> accept_on (x) (reject_on (y) b));
  initial begin
    @(posedge clk);            // cyc0
    a <= 1;
    @(posedge clk);            // cyc1: seeds into cyc2
    a <= 0;
    @(posedge clk);            // cyc2: the attempt resolves here
    @(posedge clk);
    $finish;
  end
  initial begin )") + std::string(drive) + R"( end
endmodule
)");
    };

    // Neither condition: the attempt matches on `b`, so nothing is reported and
    // the two cases below are both departures from a silent baseline.
    CHECK(reports("") == "");
    // The inner reject alone turns that match into a failure, which is what makes
    // the last case a genuine precedence test rather than a reject that never
    // fired.
    CHECK(reports("#22 y = 1;") == "25");
    // The outer accept alone discharges it.
    CHECK(reports("#22 x = 1;") == "");
    // Both, on the same stimulus that reports when only the reject is high. The
    // outer accept overrides it; innermost-wins would read `25`.
    CHECK(reports("#22 x = 1; y = 1;") == "");
}

// How many times `needle` occurs in `hay`. The pass/cover cases below turn on a
// report happening ONCE rather than merely happening.
static size_t count_of(std::string_view hay, std::string_view needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string_view::npos;
         at = hay.find(needle, at + needle.size())) {
        ++n;
    }

    return n;
}

TEST_CASE("a twice-matching attempt reports only its first failing obligation") {
    // LRM_NOTES.md 40's repro in miniature. `a ##[1:2] b` matches at tick 2 and
    // again at tick 3 from the single `a` at tick 1, seeding obligations that
    // check `ok` at ticks 3 and 4. Both fail, and both oracles report once.
    //
    // Reporting per obligation reads `35 45`.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) (a ##[1:2] b) |=> ok);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1: a high
    a <= 0; b <= 1;
    @(posedge clk);            // tick2: the ##1 match ends
    @(posedge clk);            // tick3: the ##2 match ends; obligation 1 FAILS
    b <= 0;
    @(posedge clk);            // tick4: obligation 2 would fail here
    @(posedge clk);
    $finish;
  end
endmodule
)") == "35");
}

TEST_CASE("a failed attempt does not report a later obligation's pass") {
    // The same shape with `ok` high at tick 4, so the attempt's SECOND obligation
    // passes after its first has already failed. A failure resolves the attempt,
    // so the pass is not the attempt's and no action block runs for it.
    //
    // Per-obligation verdicts print MM-PASS here.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) (a ##[1:2] b) |=> ok) $display("[%0t] MM-PASS", $time);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1
    a <= 0; b <= 1;
    @(posedge clk);            // tick2: the ##1 match ends
    @(posedge clk);            // tick3: the ##2 match ends; obligation 1 FAILS
    b <= 0; ok <= 1;
    @(posedge clk);            // tick4: obligation 2 sees ok=1
    @(posedge clk);
    $finish;
  end
endmodule
)");
    CHECK(count_of(out, "MM-PASS") == 0);
    CHECK(count_of(out, "assertion failed") == 1);
}

TEST_CASE("an attempt passes at its last obligation, not its first") {
    // Both obligations pass, so the attempt does too -- once, and in the cycle the
    // LATER one resolves. This is the case that rules out plain report coalescing:
    // suppressing all but the first report would put the pass at 35.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) (a ##[1:2] b) |=> ok) $display("[%0t] MM-PASS", $time);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1
    a <= 0; b <= 1; ok <= 1;
    @(posedge clk);            // tick2: the ##1 match ends
    @(posedge clk);            // tick3: the ##2 match ends; obligation 1 passes
    b <= 0;
    @(posedge clk);            // tick4: obligation 2 passes -> the attempt passes
    ok <= 0;
    @(posedge clk);
    $finish;
  end
endmodule
)");
    CHECK(count_of(out, "MM-PASS") == 1);
    CHECK(out.find("[45] MM-PASS") != std::string::npos);
    CHECK(count_of(out, "assertion failed") == 0);
}

TEST_CASE("an attempt whose second obligation fails reports only that failure") {
    // Obligation 1 passes at tick 3 and obligation 2 fails at tick 4. The pass was
    // never the attempt's -- an obligation was still owed -- so the only report is
    // the failure, and it is at the LATER cycle.
    //
    // Per-obligation verdicts print MM-PASS at 35 as well as failing at 45.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) (a ##[1:2] b) |=> ok) $display("[%0t] MM-PASS", $time);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1
    a <= 0; b <= 1; ok <= 1;
    @(posedge clk);            // tick2: the ##1 match ends
    @(posedge clk);            // tick3: the ##2 match ends; obligation 1 passes
    b <= 0; ok <= 0;
    @(posedge clk);            // tick4: obligation 2 FAILS
    @(posedge clk);
    $finish;
  end
endmodule
)");
    CHECK(count_of(out, "MM-PASS") == 0);
    CHECK(count_of(out, "assertion failed") == 1);
    CHECK(out.find("[45]\n") != std::string::npos);
}

TEST_CASE("an attempt's pass waits for its antecedent window to close") {
    // Only ONE obligation here: `b` is high at tick 2 alone, so `a ##[1:3] b`
    // matches once and the obligation passes at tick 3. The attempt still cannot
    // pass there -- its ##2 and ##3 threads are alive and could seed another
    // obligation -- so the verdict lands at tick 4, when the last of them dies.
    //
    // Reporting the pass where the obligation resolved puts it at 35.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) (a ##[1:3] b) |=> ok) $display("[%0t] MM-PASS", $time);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1
    a <= 0; b <= 1; ok <= 1;
    @(posedge clk);            // tick2: the only match ends here
    b <= 0;
    @(posedge clk);            // tick3: the obligation passes; no ##2 match
    ok <= 0;
    @(posedge clk);            // tick4: no ##3 match -- the window closes
    @(posedge clk);
    $finish;
  end
endmodule
)");
    CHECK(count_of(out, "MM-PASS") == 1);
    CHECK(out.find("[45] MM-PASS") != std::string::npos);
}

TEST_CASE("a cover of an implication counts a twice-matching attempt once") {
    // A cover counts attempts, not obligations (LRM 16.12.6 read the way both
    // oracles implement it), so an antecedent matching twice with both consequents
    // holding is ONE hit -- in the cycle the attempt settles.
    //
    // Counting per obligation hits twice, at 35 and 45.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ci: cover property (@(posedge clk) (a ##[1:2] b) |=> ok) $display("[%0t] CI-HIT", $time);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1
    a <= 0; b <= 1; ok <= 1;
    @(posedge clk);            // tick2: the ##1 match ends
    @(posedge clk);            // tick3: the ##2 match ends; obligation 1 passes
    b <= 0;
    @(posedge clk);            // tick4: obligation 2 passes
    ok <= 0;
    @(posedge clk);
    $finish;
  end
endmodule
)");
    CHECK(count_of(out, "CI-HIT") == 1);
    CHECK(out.find("[45] CI-HIT") != std::string::npos);
}

TEST_CASE("a cover sequence counts every match where a cover property counts attempts") {
    // The design of the case above, verbatim, with `cover property` replaced by
    // `cover sequence`. That is the whole difference the LRM draws (16.12.6): a
    // cover property reports how many ATTEMPTS succeeded, a cover sequence how
    // many times the sequence MATCHED, and an attempt can match more than once.
    //
    // Here the antecedent matches at tick2 and tick3, so the two obligations pass
    // at tick3 (35) and tick4 (45). Grouped into one attempt that is a single
    // cover-property hit at 45; counted per match it is two.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  cs: cover sequence (@(posedge clk) (a ##[1:2] b) |=> ok) $display("[%0t] CS-HIT", $time);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1
    a <= 0; b <= 1; ok <= 1;
    @(posedge clk);            // tick2: the ##1 match ends
    @(posedge clk);            // tick3: the ##2 match ends; obligation 1 passes
    b <= 0;
    @(posedge clk);            // tick4: obligation 2 passes
    ok <= 0;
    @(posedge clk);
    $finish;
  end
endmodule
)");
    CHECK(count_of(out, "CS-HIT") == 2);
    CHECK(out.find("[35] CS-HIT") != std::string::npos);
    CHECK(out.find("[45] CS-HIT") != std::string::npos);
}

TEST_CASE("a restrict whose property fails reports nothing at all") {
    // The behavioural half of the structural check above, over the trace of "two
    // attempts of one assertion each keep their own verdict" below: two attempts
    // match `a ##1 b` and both consequents are low, so an assert reports at 35 and
    // 45. An empty report set only means something next to a non-empty one, so the
    // same trace is run both ways.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) (a ##1 b) |=> ok);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1: attempt A starts
    b <= 1;
    @(posedge clk);            // tick2: attempt B starts; A matches
    a <= 0;
    @(posedge clk);            // tick3: B matches; A's obligation FAILS
    b <= 0;
    @(posedge clk);            // tick4: B's obligation FAILS
    @(posedge clk);
    $finish;
  end
endmodule
)") == "35 45");

    // Same property, same trace, `restrict`: both attempts still fail, and the
    // directive still says nothing. LRM 16.12 gives restrict no simulation
    // verdict -- it constrains what a formal tool may drive, and slang enforces
    // the silence by rejecting an action block on one.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  restrict property (@(posedge clk) (a ##1 b) |=> ok);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1: attempt A starts
    b <= 1;
    @(posedge clk);            // tick2: attempt B starts; A matches
    a <= 0;
    @(posedge clk);            // tick3: B matches; A's obligation FAILS
    b <= 0;
    @(posedge clk);            // tick4: B's obligation FAILS
    @(posedge clk);
    $finish;
  end
endmodule
)").empty());
}

TEST_CASE("a cover does not count an attempt one of whose obligations failed") {
    // The same cover with the second consequent low. The attempt does not pass, so
    // it is not covered at all -- the earlier obligation's match is not a hit of
    // its own. This is the half of the cover rule that a per-obligation tally gets
    // wrong in the other direction, hitting once at 35.
    const std::string out = sva_run_capture(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ci: cover property (@(posedge clk) (a ##[1:2] b) |=> ok) $display("[%0t] CI-HIT", $time);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1
    a <= 0; b <= 1; ok <= 1;
    @(posedge clk);            // tick2: the ##1 match ends
    @(posedge clk);            // tick3: the ##2 match ends; obligation 1 passes
    b <= 0; ok <= 0;
    @(posedge clk);            // tick4: obligation 2 FAILS
    @(posedge clk);
    $finish;
  end
endmodule
)");
    CHECK(count_of(out, "CI-HIT") == 0);
}

TEST_CASE("two attempts of one assertion each keep their own verdict") {
    // The guard on the other side of the grouping: `a` is high at ticks 1 and 2, so
    // two DISTINCT attempts each match `a ##1 b` once and each fail, one cycle
    // apart. Grouping keyed on anything coarser than the attempt -- an
    // assertion-wide "already reported" flag, or an id ring too small to keep two
    // live attempts apart -- swallows the second.
    //
    // This one holds before the fix as well as after; it is here to fail if the
    // per-attempt machinery ever over-merges, which is the failure mode the rest of
    // these cases cannot see.
    CHECK(report_times(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 0, b = 0, ok = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) (a ##1 b) |=> ok);
  initial begin
    @(posedge clk);            // tick0
    a <= 1;
    @(posedge clk);            // tick1: attempt A starts
    b <= 1;
    @(posedge clk);            // tick2: a still high -> attempt B starts; A matches
    a <= 0;
    @(posedge clk);            // tick3: B matches; A's obligation FAILS
    b <= 0;
    @(posedge clk);            // tick4: B's obligation FAILS
    @(posedge clk);
    $finish;
  end
endmodule
)") == "35 45");
}

// -- Assertion control (LRM 20.12) -------------------------------------------
//
// One trace serves the first four cases, so that what changes between them is
// only the control task. `a` is high and `b` low for the whole run, so `a |=> b`
// starts an attempt at every tick and every one of them fails one tick later:
// ticks at 5, 15, ..., 75, and an unmodified run reports at 15 through 75.
//
// The control tasks fire at 22 and 52, BETWEEN ticks, which is the interesting
// placement: at 22 the attempt whose antecedent matched at 15 is already in
// flight and owes a verdict at 25, and that verdict is exactly what separates
// `off` from `kill`.
constexpr std::string_view control_trace = R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 1;
  bit b = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) a |=> b);
  initial begin
    #22 CONTROL_OFF;
    #30 CONTROL_ON;
  end
  initial #78 $finish;
endmodule
)";

// Substitute one placeholder in a fixture. The control cases differ only in the
// task they run, so the trace itself is written once and the case supplies the
// line -- what a reader has to compare between two expectations is then exactly
// the difference between two control tasks.
std::string substituted(std::string_view source, std::string_view token, std::string_view with) {
    std::string out(source);
    out.replace(out.find(token), token.size(), with);
    return out;
}

std::string control_run(std::string_view stop, std::string_view start) {
    return report_times(substituted(substituted(control_trace, "CONTROL_OFF", stop), "CONTROL_ON", start));
}

TEST_CASE("assertion control leaves an uncontrolled design alone") {
    // The baseline the three cases below are read against. It also pins the
    // shape of the trace: one report per tick from 15, so any hole in a later
    // case is a suppression and not an artefact of the stimulus.
    CHECK(control_run("$display(\"[control]\")", "$display(\"[control]\")") ==
          "15 25 35 45 55 65 75");
}

TEST_CASE("$assertoff stops attempts starting and lets a pending one finish") {
    // THE case for what `off` means (LRM 20.12): "No new attempts will be
    // started. Attempts that are already executing ... are not affected."
    //
    // 25 survives and 35 does not, and the pair is the whole semantics. The
    // attempt reporting at 25 was seeded by an antecedent that matched at 15,
    // before the task ran -- it is in flight, so it runs to its verdict. The one
    // that would have reported at 35 needed a fresh antecedent match at 25, and
    // that is a new attempt, which is what the enable gates.
    //
    // Gate the advance or the verdict instead of the seed and 25 disappears with
    // the rest. Gate nothing and the run is the baseline. Resuming at 52 puts the
    // first new antecedent match at 55 and so the first new report at 65: an
    // implication costs a tick between the two, and reading `15 25 55 ...` here
    // would mean the seed was let through a tick early.
    CHECK(control_run("$assertoff", "$asserton") == "15 25 65 75");
}

TEST_CASE("$assertkill also abandons the attempt $assertoff would have finished") {
    // Same trace, same instants, one word different -- and 25 is gone. That is
    // the only difference `kill` is allowed to make over `off`, so a change here
    // that also moved 65 or 75 would mean the kill outlived its cycle rather than
    // being the one-cycle reset it is built as.
    CHECK(control_run("$assertkill", "$asserton") == "15 65 75");
}

TEST_CASE("$assertfailoff hides the report while the automaton keeps running") {
    // The filters are not the enable. `55` is the proof: its attempt's antecedent
    // matched at 45, while reporting was off, and the attempt still ran to a
    // verdict that lands once reporting is back. Under `$assertoff` the same
    // instants give `15 25 65 75` -- no 55, because no attempt started at 45 to
    // report at 55, and an extra 25, because the filter suppresses a verdict the
    // enable never stops.
    //
    // So the two mechanisms differ in both directions on one trace, which is what
    // makes this case able to fail if they were ever wired to the same bit.
    CHECK(control_run("$assertfailoff", "$assertfailon") == "15 55 65 75");
}

TEST_CASE("a bare sequence takes the same control as an implication") {
    // The other seed path. With an antecedent the enable gates the trigger's
    // first states and the seed is left alone -- an in-flight attempt reaching
    // its obligation must not be stopped. With no antecedent there is no trigger
    // to gate and the seed IS the start, so it takes the gate instead. Two
    // different lines of emit_monitor, and this pins the second to the same
    // observable behaviour as the first.
    //
    // `a ##1 b` with a high and b low starts an attempt every tick and fails it
    // the next, so the report sets are the ones the implication cases produce,
    // instant for instant.
    const auto bare = [](std::string_view stop, std::string_view start) {
        return report_times(substituted(substituted(R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 1, b = 0;
  always @(posedge clk) $display("[%0t]", $time);
  ap: assert property (@(posedge clk) a ##1 b);
  initial begin
    #22 CONTROL_OFF;
    #30 CONTROL_ON;
  end
  initial #78 $finish;
endmodule
)",
                                                    "CONTROL_OFF",
                                                    stop),
                                       "CONTROL_ON",
                                       start));
    };

    CHECK(bare("$display(\"[control]\")", "$display(\"[control]\")") == "15 25 35 45 55 65 75");
    CHECK(bare("$assertoff", "$asserton") == "15 25 65 75");
    CHECK(bare("$assertkill", "$asserton") == "15 65 75");
    CHECK(bare("$assertfailoff", "$assertfailon") == "15 55 65 75");
}

// Three assertions, one per level: `tp` in the top, `mp` in u1, `lp` in u1.u2.
// All three fail at every tick from 15, so a report set counts how many are
// still enabled -- "35" means one survived that tick and "35 35" means two.
constexpr std::string_view control_hier = R"(
module leaf(input bit clk, input bit a, input bit b);
  lp: assert property (@(posedge clk) a |=> b);
endmodule
module mid(input bit clk, input bit a, input bit b);
  mp: assert property (@(posedge clk) a |=> b);
  leaf u2(.clk(clk), .a(a), .b(b));
endmodule
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 1, b = 0;
  always @(posedge clk) $display("[%0t]", $time);
  mid u1(.clk(clk), .a(a), .b(b));
  tp: assert property (@(posedge clk) a |=> b);
  initial #22 CONTROL;
  initial #48 $finish;
endmodule
)";

std::string control_hier_run(std::string_view control) {
    return report_times(substituted(control_hier, "CONTROL", control));
}

TEST_CASE("an assertion control task addresses the scope it names") {
    // Ticks 15 and 25 are three reports each either way: 15 is before the task
    // runs, and 25 belongs to attempts already in flight at 22. What the target
    // decides is 35 and 45.
    //
    // Every assertion, named by leaving the list off entirely.
    CHECK(control_hier_run("$assertoff") == "15 15 15 25 25 25");
    // u1 and everything under it: `mp` and `lp` stop, `tp` in the top does not.
    CHECK(control_hier_run("$assertoff(0, u1)") == "15 15 15 25 25 25 35 45");
    // One assertion by name. A label makes a scope slang resolves the
    // hierarchical name to, which is what LRM 20.12's list_of_scopes_or_assertions
    // means by naming an assertion.
    CHECK(control_hier_run("$assertoff(0, u1.u2.lp)") == "15 15 15 25 25 25 35 35 45 45");
}

TEST_CASE("an assertion control task's levels bounds how far down it reaches") {
    // 1 is the named scope alone (the $dumpvars rule 20.12 defers to), so `mp`
    // stops and `lp` one level below it does not: two reports left per tick.
    CHECK(control_hier_run("$assertoff(1, u1)") == "15 15 15 25 25 25 35 35 45 45");
    // 2 reaches u1.u2 as well, and 0 means every level below -- the same set
    // here, which is what makes the pair a check on the counting rather than on
    // one arithmetic accident.
    CHECK(control_hier_run("$assertoff(2, u1)") == "15 15 15 25 25 25 35 45");
    CHECK(control_hier_run("$assertoff(0, u1)") == "15 15 15 25 25 25 35 45");
}

// A cover and an assert side by side, each with an action block that prints its
// own marker, so a directive_type filter is visible as one running while the
// other does not. The cover is a bare sequence: an implication would cover
// vacuously and slang warns about exactly that.
constexpr std::string_view control_actions = R"(
module t;
  bit clk = 0;
  always #5 clk = ~clk;
  bit a = 1, b = 1;
  always @(posedge clk) $display("[%0t]", $time);
  cp: cover property (@(posedge clk) a ##1 b) $display("cover hit");
  ap: assert property (@(posedge clk) a |=> b) $display("assert pass");
  initial begin CONTROL end
  initial #38 $finish;
endmodule
)";

std::string control_action_run(std::string_view control, std::string_view marker) {
    return report_times(substituted(control_actions, "CONTROL", control), marker);
}

TEST_CASE("$assertcontrol's directive_type picks which directives it controls") {
    // Both actions run at 15, 25 and 35 with nothing controlling them.
    CHECK(control_action_run("", "cover hit") == "15 25 35");
    CHECK(control_action_run("", "assert pass") == "15 25 35");
    // PassOff over concurrent ASSERT directives only (LRM Table 20-7 bit 1): the
    // assert's pass action stops and the cover's match action does not.
    CHECK(control_action_run("#12 $assertcontrol(7, 1, 1);", "assert pass") == "");
    CHECK(control_action_run("#12 $assertcontrol(7, 1, 1);", "cover hit") == "15 25 35");
    // Bit 2 is COVER, and selects the other one.
    CHECK(control_action_run("#12 $assertcontrol(7, 1, 2);", "assert pass") == "15 25 35");
    CHECK(control_action_run("#12 $assertcontrol(7, 1, 2);", "cover hit") == "");
}

TEST_CASE("$assertcontrol LOCK holds a control state against a later task") {
    // Locked at 7, so the PassOff at 12 writes nothing and both actions keep
    // running. Without the lock the same PassOff silences both, which is the
    // second line -- so this fails if the lock select were dropped from the
    // control writes rather than merely reordered.
    CHECK(control_action_run("#7 $assertcontrol(1); #12 $assertpassoff;", "cover hit") == "15 25 35");
    CHECK(control_action_run("#7 $assertcontrol(1); #12 $assertpassoff;", "assert pass") == "15 25 35");
    CHECK(control_action_run("#12 $assertpassoff;", "cover hit") == "");
    // UNLOCK is not itself blocked by the lock it lifts, or a lock would be
    // permanent. The PassOff lands at 19, after the hit at 15 and before the
    // ones at 25 and 35, so those two are the ones it takes.
    CHECK(control_action_run("#7 $assertcontrol(1); #10 $assertcontrol(2); #2 $assertpassoff;", "cover hit") == "15");
}

TEST_CASE("a non-constant assertion control argument is refused") {
    // The control code decides which bits are emitted into which assertions, so
    // it is not a value a running process can supply -- and the message says so
    // rather than reporting the task as unsupported, which would be wrong.
    refuses(R"(
module t;
  bit clk = 0;
  int c;
  bit a = 1, b = 0;
  ap: assert property (@(posedge clk) a |=> b);
  initial begin
    c = 3;
    $assertcontrol(c);
  end
endmodule
)",
            "control_type argument of an assertion control task must be a constant");

    // The same for `levels`, which decides how much of the hierarchy is written.
    refuses(R"(
module t;
  bit clk = 0;
  int n;
  bit a = 1, b = 0;
  ap: assert property (@(posedge clk) a |=> b);
  initial begin
    n = 1;
    $assertoff(n);
  end
endmodule
)",
            "levels argument of an assertion control task must be a constant");

    // A code outside LRM Table 20-5 is a design error rather than a gap, and is
    // named as one.
    refuses(R"(
module t;
  bit clk = 0;
  bit a = 1, b = 0;
  ap: assert property (@(posedge clk) a |=> b);
  initial $assertcontrol(99);
endmodule
)",
            "control_type 99 is not one of LRM Table 20-5's codes");
}

TEST_CASE("assertion control over an immediate assertion is refused, not ignored") {
    // The default assertion_type covers immediate assertions, which lower inline
    // with no state to gate. Leaving them running under `$assertoff` would be a
    // silent divergence, so the task refuses and says how to narrow it.
    refuses(R"(
module t;
  bit clk = 0;
  bit a = 1, b = 0;
  ap: assert property (@(posedge clk) a |=> b);
  always @(posedge clk) assert (a);
  initial #12 $assertoff;
endmodule
)",
            "over immediate assertions is not supported");
}

TEST_CASE("a design with no control task carries no control state") {
    // The whole mechanism is allocated only for a design that calls a control
    // task, so an ordinary assertion's emitted state is exactly what it was.
    LowerResult       out;
    const ir::Module& m = lower_for_monitor(R"(
module t;
  bit clk;
  bit a, b;
  ap: assert property (@(posedge clk) a |=> b);
endmodule
)",
                                            out);
    CHECK(out.ok);
    for (const ir::SignalInfo& s : m.signals()) {
        CHECK(s.name.find("sva.ctl") == std::string::npos);
    }

    // And a design that does call one carries exactly the five bits, once.
    LowerResult       ctl;
    const ir::Module& cm = lower_for_monitor(R"(
module t;
  bit clk;
  bit a, b;
  ap: assert property (@(posedge clk) a |=> b);
  initial $assertoff;
endmodule
)",
                                             ctl);
    CHECK(ctl.ok);
    CHECK(find_signal(cm, "sva.ctl0.off") != nullptr);
    CHECK(find_signal(cm, "sva.ctl0.kill") != nullptr);
    CHECK(find_signal(cm, "sva.ctl0.poff") != nullptr);
    CHECK(find_signal(cm, "sva.ctl0.foff") != nullptr);
    CHECK(find_signal(cm, "sva.ctl0.lock") != nullptr);
    CHECK(find_signal(cm, "sva.ctl1.off") == nullptr);
    // The monitor's own state is untouched by any of it.
    CHECK(state_width(cm, "sva.0.pend0") == 1);
    CHECK(state_width(cm, "sva.0.clk") == 1);
}