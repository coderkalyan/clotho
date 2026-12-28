#include <doctest/doctest.h>

#include <algorithm>

#include <format>

#include <cstdio>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Refusal.h"
#include "Subprocess.h"

using namespace clotho;
using test::reject;
using test::run_capture;

// The `->> #d e` expiry thunk is one function shared by every delayed trigger in
// the design, and the design is split into one LLVM module per definition plus a
// root. A trigger in a fork child and another in a plain process reach it from two
// modules, and LLVM's verifier rejected the second one's bare reference ("Global
// is referenced in a different module!") for every delay. The waiters observe the
// two triggers' own instants. iverilog implements no `->>`.
TEST_CASE("->> #d e in a fork child and in a plain process shares one expiry thunk") {
    const std::string out = run_capture(R"(
        module top;
          event e;
          initial begin
            fork
              ->> #1 e;
            join_none
          end
          initial ->> #2 e;
          initial begin
            @(e) $display("a t=%0t", $time);
            @(e) $display("b t=%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "a t=1\nb t=2\n");
}

// -- Event handles (LRM 15.5.5): docs/design/events.md --

// A `static` class property of event type is ordinary persistent module-signal
// storage holding a handle, so it needs no per-object machinery and works: ONE
// event shared by every instance of the class (LRM 8.9).
TEST_CASE("a static event class property is one shared event") {
    const std::string out = run_capture(R"(
        module top;
          class C;
            static event e;
            task fire(); -> e; endtask
          endclass
          int n = 0;
          initial forever begin @(C::e); n++; end
          initial begin
            C c1 = new(); C c2 = new();
            #1 c1.fire();
            #1 c2.fire();
            #1 $display("n=%0d", n);
          end
        endmodule
    )");
    CHECK(out == "n=2\n");
}

// Two instances of one module each declare events, trigger them every way
// (`->`, `->>`), wait on them (`@e`, `always @(e)`) and take event ports bound to
// different events of their parent: each keeps its own objects, though the
// module's code is compiled once (cli_test: --stat=unit-code).
TEST_CASE("twin instances keep their own events") {
    const std::string out = run_capture(R"(
        module leaf(input event go, output event done);
          event e, f;
          int n = 0, m = 0, k = 0;
          always @(e) n++;
          initial forever begin @(f); m++; $display("f t=%0t trig=%0d m=%0d", $time, f.triggered, m); end
          initial forever begin
            @(go);
            k++;
            -> e;
            ->> f;
            #1 -> done;
          end
        endmodule
        module top;
          event g0, g1, d0, d1;
          leaf u0(g0, d0);
          leaf u1(g1, d1);
          initial forever begin @(d0); $display("d0 t=%0t", $time); end
          initial forever begin @(d1); $display("d1 t=%0t", $time); end
          initial begin
            #1 -> g0;
            #2 -> g1;
            #2 ->> g0;
            #2 -> g0;
            #3 -> g1;
            #5 $display("u0 n=%0d m=%0d k=%0d u1 n=%0d m=%0d k=%0d", u0.n, u0.m, u0.k, u1.n, u1.m, u1.k);
          end
        endmodule
    )");
    CHECK(out == "f t=1 trig=1 m=1\nd0 t=2\nf t=3 trig=1 m=1\nd1 t=4\nf t=5 trig=1 m=2\nd0 t=6\n"
                 "f t=7 trig=1 m=3\nd0 t=8\nf t=10 trig=1 m=2\nd1 t=11\n"
                 "u0 n=3 m=3 k=3 u1 n=2 m=2 k=2\n");
}

// `->> @(x) e` / `->> repeat(n) @(x) e` (LRM 15.5.1): a DETACHED one-shot
// subscription on the edge. The process does not block, and when the edge matures
// the subscription the event is triggered in the NBA region. Registrations are
// runtime-owned and growable, which is what a static wait bucket could not bound.
TEST_CASE("an event-controlled nonblocking trigger fires from a detached subscription") {
    SUBCASE("does not block, fires on the edge") {
        const std::string out = run_capture(R"(
            module top;
              logic clk = 0; event e;
              initial begin @(e); $display("woke t=%0t", $time); end
              initial begin ->> @(posedge clk) e; #1 $display("free t=%0t", $time); end
              initial begin #5 clk = 1; #5 $finish; end
            endmodule
        )");
        CHECK(out.find("free t=1") != std::string::npos);
        CHECK(out.find("woke t=5") != std::string::npos);
    }
    SUBCASE("repeat(n) waits for the nth occurrence") {
        CHECK(run_capture(R"(
            module top;
              logic clk = 0; event e;
              initial begin @(e); $display("woke t=%0t", $time); end
              initial ->> repeat(2) @(posedge clk) e;
              initial begin #2 clk=1; #2 clk=0; #2 clk=1; #4 $finish; end
            endmodule
        )").find("woke t=6") != std::string::npos);
    }
    SUBCASE("the wake lands in the NBA region") {
        CHECK(run_capture(R"(
            module top;
              logic clk = 0; event e; logic [7:0] q = 0;
              initial begin @(e); $display("q=%02h", q); end
              initial ->> @(posedge clk) e;
              initial begin #5 q <= 8'hAA; clk = 1; #5 $finish; end
            endmodule
        )").find("q=aa") != std::string::npos);
    }
    SUBCASE("registrations are unbounded") {
        CHECK(run_capture(R"(
            module top;
              logic clk = 0; event e; int n = 0;
              initial forever begin @(e); n++; end
              initial begin
                for (int i = 0; i < 300; i++) ->> @(posedge clk) e;
                #1 clk = 1;
                #2 $display("n=%0d", n);
              end
            endmodule
        )") == "n=1\n");
    }
}

// A per-instance event class property is one event PER OBJECT: the body's leaf is
// bound by emit_class_body_init at `new` time, from the runtime object pool.
TEST_CASE("a per-instance event class property is one event per object") {
    const std::string out = run_capture(R"(
        module top;
          class C; event e; endclass
          int n1 = 0, n2 = 0;
          C c1, c2;
          initial begin
            c1 = new(); c2 = new();
            fork forever begin @(c1.e); n1++; end join_none
            fork forever begin @(c2.e); n2++; end join_none
            #1 -> c1.e; #1 -> c1.e; #1 -> c2.e;
            #1 $display("n1=%0d n2=%0d", n1, n2);
          end
        endmodule
    )");
    CHECK(out == "n1=2 n2=1\n");
}

// -- Event control on a class property (LRM 9.4.2) ---------------------------
//
// A class property is heap storage inside an object, so it owns none of the
// per-signal wait machinery. All three shapes below failed before the change
// notifiers landed: `@p` and `@(obj.p)` reported the property as an unknown
// signal, and `wait(p)` (tests/wait_test.cpp) parked on an empty event list and
// hung with no diagnostic at all. Verilator 5.050 is the oracle -- it prints
// `woke at 1` for the first two -- while iverilog 13 rejects every one of them
// ("cannot synthesize expression: @.<0>"), so it is no oracle here.

// randomize() writes its rand properties through the same store path, so a
// waited-on rand property wakes.
TEST_CASE("a rand class property written by randomize wakes its waiter") {
    const std::string out = run_capture(R"(
        module m;
            class C;
                rand bit [7:0] v;
                task w(); @v; $display("woke at %0t", $time); endtask
            endclass
            C c;
            int ok;
            initial begin
                c = new;
                fork c.w(); join_none
                #1 ok = c.randomize();
                #1;
            end
        endmodule
    )");
    CHECK(out == "woke at 1\n");
}

// LRM 8.4: reaching a non-static member through a null handle is a located
// fatal, and the object is resolved when the statement RUNS -- so the report
// carries the time the `@` was reached (1 s), not time zero. The point of the
// case is that an unresolvable object is loud, never a silent park.
TEST_CASE("an event control on a property of a null handle is a located fatal") {
    constexpr std::string_view src = R"(
        module m;
            class E; bit raised; endclass
            E e;
            initial begin
                #1 @(e.raised);
                $display("UNREACHABLE");
            end
        endmodule
    )";
    const LowerResult          r   = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    // The fatal exits the process, so the run needs one of its own. The report
    // itself goes to stderr (rt_null_handle); what stdout must show is that the
    // statement after the `@` never ran -- loud abort, not a silent fall-through
    // and not a silent park.
    CHECK(test::run_design_subprocess(src).find("UNREACHABLE") == std::string::npos);
}

// A shallow copy (LRM 8.12) copies the property VALUES. It must not copy the
// notifier handle: doing so would alias one waiter list into two objects and
// orphan every waiter already parked on the destination's own notifier -- a
// silent hang for a process that was correctly waiting.
TEST_CASE("a shallow copy does not alias or steal a change notifier") {
    const std::string out = run_capture(R"(
        module m;
            class C; bit on; endclass
            C a, b;
            initial begin
                a = new;
                fork begin @(a.on); $display("a woke at %0t", $time); end join_none
                #1 b = new a;
                #1 b.on = 1;
                #1 a.on = 1;
                #1 $display("a.on=%b b.on=%b", a.on, b.on);
            end
        endmodule
    )");
    CHECK(out == "a woke at 3\na.on=1 b.on=1\n");
}

// -- Event-typed class properties: the wait side (LRM 9.4.2 over 15.5.1) --------
//
// An event property needs no change notifier: the property IS an object with a
// waiter list, the very one `-> e` fires. What was missing was the RESOLUTION of
// a bare `@e` inside a method to `this`'s property: event_signal reported
// "reference to unknown signal", because a property is heap storage, not a
// signal. The wait now parks on the handle the property holds when the wait
// executes (event_wait_needs_handle), the path `@(obj.e)` always took.

// A wait on a member of a virtual interface NO instance of which exists is the
// located LRM 25.9 run-time fatal the access paths already emit -- not a
// compile-time refusal of the whole method. The old path left the event list
// empty and refused with an internal invariant's wording ("intra-body event
// wait has no signal events").
TEST_CASE("an event wait through a never-bound virtual interface is a located run-time fatal") {
    constexpr std::string_view src = R"(
        interface never_if; logic clk; endinterface
        module m;
            class C;
                virtual never_if vif;
                task w(); @(posedge vif.clk); $display("UNREACHABLE"); endtask
            endclass
            C c;
            initial begin c = new; c.w(); end
        endmodule
    )";
    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    const test::DesignRun run = test::run_design_captured(src);
    CHECK(run.out.find("UNREACHABLE") == std::string::npos);
    CHECK(run.err.find("use of a null virtual interface") != std::string::npos);
}

namespace {

// Run `source` under the default lowering and under each gate that lowers an always process
// differently: -O, no thunks, no fusion.
void check_every_config(std::string_view source, const std::string& expected) {
    CHECK(run_capture(source) == expected);
    CHECK(run_capture(source, { .o3 = true }) == expected);
    CHECK(run_capture(source, { .thunk = false }) == expected);
    CHECK(run_capture(source, { .fuse = false }) == expected);
}

} // namespace

// `expect` (16.17) blocks the process until its property has a verdict, and parks it in a queue
// the monitor drains in the Reactive region. A wake from the leading control resumed the process
// at t=3 with no verdict, so "after" printed before the property was decided. Icarus Verilog 13
// has no `expect`, so the expected text is derived from the clause as the code cites it (not
// read: no copy of the LRM was available). The property passes at the clk posedge at t=5, where
// a=1, the action block runs, and the statement after the expect follows it.
TEST_CASE("an expect under an always is not resumed by the leading control") {
    constexpr std::string_view src = R"(
        module t;
          reg clk = 0, go = 0, a = 0;
          always @(posedge go) begin
            expect (@(posedge clk) a) $display("%0t pass", $time); else $display("%0t fail", $time);
            $display("%0t after", $time);
          end
          initial begin #1 go = 1; #1 go = 0; #1 go = 1; #1 a = 1; #1 clk = 1; #5 $finish; end
        endmodule
    )";
    check_every_config(src, "5 pass\n5 after\n");
}

// LRM 9.4.2.2 example 4: the outer `@*` of the always block is `@(a or b or c or d)`
// and the inner one, over `x = c ^ d`, is `@(c or d)`.
TEST_CASE("implicit @* nested in an always @*") {
    const std::string out = run_capture(R"(
        module top;
          logic a = 0, b = 0, c = 0, d = 0, x;
          always @* begin
            x = a ^ b; $display("outer %0t %b", $time, x);
            @* x = c ^ d; $display("inner %0t %b", $time, x);
          end
          initial begin #1 a = 1; #1 c = 1; #1 b = 1; #1 $finish; end
        endmodule
    )");
    CHECK(out == "outer 1 1\ninner 2 1\nouter 3 0\n");
}

// The time-zero run of an `always_comb` that reads a virtual-interface member is the
// one LRM 9.2.2.2 fixes (LRM_NOTES 44), after every initial and always has run to its
// first suspension -- not in the Inactive region a `#0` stands for. So an initial sees
// the declaration value (x) before it and the settled one after `#0` and after an
// `@(y)` armed at time zero, exactly as with an always_comb over a plain signal.
TEST_CASE("always_comb over a virtual-interface member starts as a plain one does") {
    const auto design = [](std::string_view decls, std::string_view read) {
        return std::string("interface ifc; logic a = 1; endinterface\nmodule top;\n") + std::string(decls) +
               "\n  always_comb y = " + std::string(read) +
               ";\n  initial begin $display(\"first %b\", y); #0 $display(\"after #0 %b\", y); end\n"
               "  initial begin @(y) $display(\"event %b at %0t\", y, $time); end\n"
               "  initial begin @(y) #0 $display(\"event #0 %b\", y); end\n"
               "endmodule\n";
    };
    const std::string vif   = run_capture(design("ifc i(); virtual ifc vif = i; logic y;", "vif.a"));
    const std::string plain = run_capture(design("logic a = 1; logic y;", "a"));
    CHECK(vif == plain);
    CHECK(vif == "first x\nevent 1 at 0\nafter #0 1\nevent #0 1\n");
}

// An unpacked struct or fixed-array class property is one variable (LRM 9.4.2.2): a change
// anywhere in it wakes `@*` and `@(obj.s.f)`, a store of the same value wakes nothing. No
// oracle parses classes or unpacked structs; the expectations are the clauses'.
TEST_CASE("always @* wakes on a change anywhere in an aggregate class property") {
    const std::string out = run_capture(R"(
        typedef struct { int f; int g; string t; } s_t;
        class C; s_t s; int a[2]; endclass
        module top;
          C obj = new, o2 = new; int y;
          always @* begin $display("W %0t", $time); y = obj.s.f + obj.a[1]; end
          initial begin
            #1 obj.s.f = 5; #1 obj.s.f = 5; #1 obj.s.g = 6; #1 obj.a[1] = 2;
            #1 obj.s.t = "x"; #1 obj.s = o2.s; #1 obj.a = o2.a; #1 $finish;
          end
        endmodule
    )");
    CHECK(out == "W 1\nW 3\nW 4\nW 5\nW 6\nW 7\n");
}

// An explicit control evaluates its expression where the wait begins, so a null class handle
// in a term of a list, or in a lone compound term, is the located fatal of LRM 8.4 that
// `@(obj.x)` already gives, at the time the wait is reached (1 s), not at time zero. An
// inferred `@*` parks on the handle instead (LRM_NOTES 57, 58). Before: the list fataled at
// time zero, from the net its term was synthesized into, ahead of the first statement. Out of
// process because the report ends the run.
TEST_CASE("an event list or compound term over a property of a null handle is a located fatal") {
    for (const char* control : { "@(obj.s.f or obj.k)", "@(obj.k or obj.s.f)", "@(obj.s.f)" }) {
        const std::string src = std::string(R"(
            typedef struct { int f; } s_t;
            class C; s_t s; int k; endclass
            module top;
              C obj;
              initial begin
                $display("before");
                #1 )") + control + R"(;
                $display("UNREACHABLE");
              end
            endmodule
        )";
        const test::DesignRun run = test::run_design_captured(src);
        INFO(control);
        CHECK(run.out == "before\n");
        CHECK(test::design_exit_code(run) != 0);
        CHECK(run.err.find("fatal: dereference of a null class handle") != std::string::npos);
        CHECK(run.err.find("the handle holds no object at 1 s") != std::string::npos);
    }
}

// Refused for now (docs/TODO.md): a list mixing a property or virtual-interface member with a
// signal or an event, and `->> @(m) e` / `x <= @(m) y` over a member. The first would lose what
// the signal's own wait catches (a pulse that reverts before the waiter runs, a second trigger
// in the step the wait began in); the others register a detached subscription on a signal and
// edge. Both used to be accepted and never woke on the member (silently).
TEST_CASE("a class property mixed with a signal or an event in a list, or over a detached control, is refused") {
    const std::string decls = R"(
        typedef struct { int f; } s_t;
        class C; s_t s; int k; endclass
        module m; C obj = new; logic b; event e, d; int x, y;
    )";
    const auto refused = [&](std::string_view body, std::string_view message) {
        const std::string err = reject(decls + "initial begin " + std::string(body) + " end endmodule");
        INFO(body);
        CHECK(err.find(message) != std::string::npos);
    };
    constexpr std::string_view mixed = "an event list mixing a class-property or virtual-interface member";
    constexpr std::string_view detached = "over a class-property or virtual-interface member is not supported yet";
    refused("@(obj.s.f or b);", mixed);
    refused("@(b or obj.s.f);", mixed);
    refused("@(obj.s.f or e);", mixed);
    refused("@(posedge b or obj.s.f or obj.k);", mixed);
    refused("->> @(obj.s.f) d;", detached);
    refused("->> @(obj.k) d;", detached);
    refused("x <= @(obj.s.f) y;", detached);
}

TEST_CASE("@* cannot be an intra-assignment event control (9.4.2.2)") {
    for (const char* const stmt :
         { "a = @* b;", "a <= @* b;", "a = repeat (2) @* b;", "a <= repeat (2) @(*) b;", "s = @* t;", "->> @* e;" }) {
        const LowerResult r =
          lower_text(std::format("module m; int a, b; string s, t; event e; task u(); {} endtask endmodule", stmt));
        INFO(stmt);
        clotho::test::check_error(r, ErrorReason::Illegal, "@* is only allowed before a statement");
        // And nothing else is said about it: `@*` is an event control, under `repeat` too.
        CHECK(std::ranges::count(r.diagnostics, Severity::Error, &Diagnostic::severity) == 1);
    }
}

// LRM 9.4.5 (and 15.5.1 for `->>`): a repeat count that is zero or less, x or z
// leaves no repeat construct, so the trigger waits for no event. The signed -1
// is not the large unsigned number.
TEST_CASE("->> repeat of no count triggers in the current time step") {
    CHECK(run_capture(R"(
        module top;
          bit clk;
          event zero, negative, unknown;
          initial @(zero) $display("zero t=%0t", $time);
          initial @(negative) $display("negative t=%0t", $time);
          initial @(unknown) $display("unknown t=%0t", $time);
          initial begin
            #1;
            ->> repeat (0) @(posedge clk) zero;
            #1;
            ->> repeat (-1) @(posedge clk) negative;
            #1;
            ->> repeat (2'bx1) @(posedge clk) unknown;
            #1 clk = 1;
          end
        endmodule
    )") == "zero t=1\nnegative t=2\nunknown t=3\n");
}

// LRM 9.4.5: the trigger waits for the number of occurrences the count names,
// one beyond any width of countdown included.
TEST_CASE("->> repeat of a huge count keeps waiting") {
    CHECK(run_capture(R"(
        module top;
          bit clk;
          event wide, real_count;
          initial @(wide) $display("wide");
          initial @(real_count) $display("real");
          initial begin
            ->> repeat (64'h1_0000_0000) @(clk) wide;
            ->> repeat (1e30) @(clk) real_count;
            repeat (4) #1 clk = !clk;
            $display("done");
          end
        endmodule
    )") == "done\n");
}

// LRM 6.8: a variable initializer runs before any process exists, also through a function,
// whose writes then wake no one.
TEST_CASE("a write by a variable initializer's function wakes no process") {
    CHECK(run_capture(R"(
        module m;
          int a, b, y;
          int k = f();
          function int f(); a = 5; b = 6; return 1; endfunction
          always_comb y = a + 1;
          always @(b) $display("woke");
          initial #1 $display("%0d %0d %0d", k, a, y);
        endmodule)") == "1 5 6\n");
}

// LRM 13.3.2: only the event control after `@` in a nonblocking intra-assignment
// timing control may not refer to an automatic variable; the delay and repeat count
// are read when the statement runs.
TEST_CASE("nonblocking intra-assignment delay and repeat count may be automatic (13.3.2)") {
    CHECK(run_capture(R"(
        module m;
          bit clk = 0;
          int qd = 1, qr = 1;
          task automatic sched(int d, int n);
            q_set: begin
              qd <= #d 2;
              qr <= repeat (n) @(posedge clk) 2;
              d = 100;
              n = 100;
            end
          endtask
          initial begin
            sched(3, 2);
            #1 clk = 1;
            #1 $display("t=2 qd=%0d qr=%0d", qd, qr);
            clk = 0;
            #1 clk = 1;
            #1 $display("t=4 qd=%0d qr=%0d", qd, qr);
          end
        endmodule
    )") == "t=2 qd=1 qr=1\nt=4 qd=2 qr=2\n");

    for (const char* const stmt : {
           "q <= @(posedge v) 2;",
           "q <= @v 2;",
           "q <= repeat (n) @(posedge v) 2;",
           "q <= @(posedge clk iff v) 2;",
           "q <= @(posedge clk or posedge v) 2;",
           "q <= @(posedge arr[v]) 2;",
         }) {
        const LowerResult r = lower_text(std::format(R"(
            module m;
              bit clk, arr[4];
              int q;
              task automatic t(bit v, int n);
                {}
              endtask
            endmodule
        )",
                                                     stmt));
        INFO(stmt);
        clotho::test::check_error(r, ErrorReason::Illegal, "cannot refer to automatic variable");
    }
}

// A module with a class whose constraint block `c` has a mode, and the calls of that mode the
// cases below read: directly, and through a function that a function calls (`on2`).
static std::string with_mode_read(std::string_view body) {
    return std::string(R"(
        class C; rand bit [7:0] x; constraint c { x == 1; } endclass
        module top;
          C o = new;
          bit y;
          function automatic bit on(); return o.c.constraint_mode(); endfunction
          function automatic bit on2(); return on(); endfunction
          function automatic void off(); o.c.constraint_mode(0); endfunction
          function automatic bit setf(); o.c.constraint_mode(0); return 1; endfunction
    )") + std::string(body) +
           "\n        endmodule\n";
}

// A constraint_mode() that a process is sensitive to is refused (E0085): a change of the mode does
// not wake the process. A wait, @ and always_comb are sensitive to what the functions they call read
// (LRM 9.4.2, 9.2.2.2.1); always @* and a continuous assignment to the call in their own statement
// or expression (LRM 9.4.2.2, 10.3.2). A class member read through a handle is no operand of a
// continuous assignment or a port connection (slang refuses it), so those forms use a static block.
TEST_CASE("constraint_mode read by a process sensitive to it is refused (E0085)") {
    for (const std::string_view body : {
           "initial wait (o.c.constraint_mode() == 0) y = 1;",
           "initial wait (on() == 0) y = 1;",
           "initial wait (on2() == 0) y = 1;",
           "initial @(o.c.constraint_mode()) y = 1;",
           "initial @(on2()) y = 1;",
           "always @* y = o.c.constraint_mode();",
         }) {
        INFO(body);
        const LowerResult r = lower_text(with_mode_read(body));
        const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, "constraint_mode() in a wait, @");
        CHECK(d.code == "E0085");
    }
}

// A static block's mode is a signal that the walk does not list, so every sensitivity refuses it. A
// class member read through a handle is no operand of a continuous assignment or a port connection
// (slang refuses it), so those forms name the block through the class.
TEST_CASE("constraint_mode of a static block read in a sensitivity is refused (E0085)") {
    for (const std::string_view body : {
           "always_comb y = A::s.constraint_mode();",
           // A static method called through the class is analyzed as a function (9.2.2.2.1).
           "always_comb y = A::get();",
           "always @* y = A::s.constraint_mode();",
           "initial wait (A::s.constraint_mode() == 0) y = 1;",
           "wire w = A::s.constraint_mode();",
           "assign y = A::s.constraint_mode();",
           "sub u(.p(A::s.constraint_mode()));",
           "and g(y, A::s.constraint_mode(), 1'b1);",
         }) {
        INFO(body);
        const LowerResult r = lower_text(std::string(R"(
            class A;
              rand bit [7:0] x;
              static constraint s { x == 1; }
              static function bit get(); return s.constraint_mode(); endfunction
            endclass
            module sub(input bit p); endmodule
            module top;
              bit y;
        )") + std::string(body) + "\n            endmodule\n");
        const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, "constraint_mode() in a wait, @");
        CHECK(d.code == "E0085");
    }
}

// A set of a mode reads none, so a process sensitive to it may make it: the set form is not refused
// in any of these contexts, and the mode it sets is the one a later query reads (LRM 18.9).
TEST_CASE("constraint_mode set in a sensitivity is not refused: a set reads no mode") {
    for (const std::string_view body : {
           "always @* if (y) o.c.constraint_mode(0);",
           "always_comb if (y) o.c.constraint_mode(0);",
           "always_comb off();",
           "initial wait (setf()) y = 1;",
       }) {
        INFO(body);
        const LowerResult r = lower_text(with_mode_read(body));
        CHECK(r.ok);
    }
}

// A read that no process is made sensitive to is not refused: a query in an initial block, in $strobe
// and in $monitor (which prints on a change of its argument), and a function's reads for always @*
// (LRM 9.4.2.2) and a continuous assignment (LRM 10.3.2). always_comb is not sensitive to an object's
// members, so an object's mode there is not refused either (LRM 9.2.2.2.1, note 57).
TEST_CASE("constraint_mode read where no process waits on it is not refused") {
    for (const std::string_view body : {
           "initial y = o.c.constraint_mode();",
           "always_comb y = o.c.constraint_mode();",
           "always_comb y = on2();",
           "always_comb y = o.c.constraint_mode() != 0;",
           "initial $strobe(\"%0d\", o.c.constraint_mode());",
           "initial $monitor(\"%0d\", o.c.constraint_mode());",
           "always @* y = on();",
           "assign y = on();",
         }) {
        INFO(body);
        const LowerResult r = lower_text(with_mode_read(body));
        CHECK(r.ok);
    }
}

// A static block queried in a method that always_comb calls: always_comb is not sensitive to an
// object's members, so the walk does not enter the method and the query is not refused (LRM 9.2.2.2.1).
// An ordinary static property read in such a method does not wake the process either.
TEST_CASE("constraint_mode of a static block in an object method called from always_comb is not refused") {
    const LowerResult r = lower_text(std::string(R"(
        class C; rand bit [7:0] x; static constraint s { x == 1; }
          function automatic bit get(); return C::s.constraint_mode(); endfunction
        endclass
        module top;
          C o = new;
          bit y;
          always_comb y = o.get();
        endmodule
    )"));
    CHECK(r.ok);
}
