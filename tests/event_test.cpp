#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors task_test.cpp). Named-event
// behavior for `->` / `@(e)` / `always @(e)` was cross-checked against Icarus
// Verilog; `.triggered` is not implemented by iverilog ("Event name e can't
// have member names"), so those cases are pinned to the LRM 15.5.3 semantics
// (triggered true only within the triggering time step).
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

// Lower and return the rendered diagnostics; ok must be false (a rejected design).
std::string reject(std::string_view source) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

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
<<<<<<< HEAD

// What the refusal leaves alone: a list with no property or member term keeps the static
// path, and so keeps its store-time classification (LRM 4.6, 9.4.2): a signal that pulses
// 0 -> 1 -> 0 in one step wakes `@(a or b)` once, as it does `@(posedge b)`. iverilog 13 agrees
// on this design.
TEST_CASE("a list of signals and events still wakes on a pulse that reverts in its step") {
    const std::string out = run_capture(R"(
        module top;
          logic a = 0, b = 0;
          event e;
          int n1 = 0, n2 = 0;
          initial begin
            fork
              forever begin @(a or b) n1++; end
              forever begin @(posedge b or e) n2++; end
            join_none
            #1 b = 1; b = 0;
            #1 -> e; #0 -> e;
            #1 $display("%0d %0d", n1, n2);
          end
        endmodule
    )");
    CHECK(out == "1 3\n");
}

// A property or a virtual-interface member by itself has a wait source of its own, so a
// list of such terms and signals is no sampled wait and keeps the signal's pulse too: the
// refusal and the sampling loop are for a term that has no source of its own. Each waiter
// logs every wake of the list, and `b` pulses 0 -> 1 -> 0 in one step.
TEST_CASE("a lone property or member beside a signal in a list keeps the signal's pulse") {
    const std::string out = run_capture(R"(
        interface ifc; logic clk = 0; endinterface
        class C; int x; endclass
        module top;
          ifc i();
          virtual ifc vi = i;
          C obj = new;
          logic b = 0;
          int n1 = 0, n2 = 0;
          initial begin
            fork
              forever begin @(obj.x or b) n1++; end
              forever begin @(posedge vi.clk or b) n2++; end
            join_none
            #1 b = 1; b = 0;
            #1 obj.x = 1;
            #1 i.clk = 1;
            #1 $display("%0d %0d", n1, n2);
          end
        endmodule
    )");
    CHECK(out == "2 2\n");
}

// LRM 9.4.2: an event is a change of the expression's value, and a process waits for one only from
// when it reaches the control. A change it makes itself, one made just before, and the value the
// expression starts with are no events for it.
TEST_CASE("a wait on an expression ignores what changed before the process was waiting") {
    CHECK(run_capture(R"(
        module leaf;
          logic [3:0] v = 0; int n;
          always @(v[1]) begin n++; if (n < 5) v[1] = ~v[1]; end
        endmodule
        module top;
          typedef struct { int x; string s; } st_t;
          logic [7:0] v = 0, w = 0, z = 0, r = 0;
          int a[2], q[$], m[int], nv, na, ns, nq, nm, nf, nr, nw, nz;
          st_t s;
          leaf l0(), l1();
          function void flip(); w[7] = ~w[7]; endfunction
          task automatic set(ref logic [7:0] x); #1 x[3] = 1; endtask
          always @(v[0])     begin nv++; if (nv < 5) v[0] = ~v[0]; end
          always @(a[0])     begin na++; if (na < 5) a[0] = a[0] + 1; end
          always @(s.x)      begin ns++; if (ns < 5) s.x = s.x + 1; end
          always @(q.size()) begin nq++; if (nq < 5) q.push_back(1); end
          always @(m[1])     begin nm++; if (nm < 5) m[1] = m[1] + 1; end
          always @(w[7])     begin nf++; if (nf < 5) flip(); end
          always @(r[3])     nr++;
          always @(z[0])     nz++;
          initial begin #1 w[0] = 1; @(w[0]) nw++; end
          initial begin
            #1 v[0] = 1; a[0] = 1; s.x = 1; q.push_back(0); m[1] = 1; w[7] = 1; l0.v[1] = 1;
            set(r);
            #1 $display("own %0d %0d %0d %0d %0d %0d", nv, na, ns, nq, nm, nf);
            $display("ref %0d instances %0d %0d earlier %0d none %0d", nr, l0.n, l1.n, nw, nz);
          end
        endmodule
    )") == "own 1 1 1 1 1 1\nref 1 instances 1 0 earlier 0 none 0\n");
}

// LRM 9.4.2, 15.5.3: the expression is evaluated again at each change of an operand, so a value
// that holds only between two blocking assignments is seen. v[1] and v[7:4] are in no expression.
TEST_CASE("a wait on an expression sees a value that one process sets and takes back") {
    CHECK(run_capture(R"(
        module m;
            logic [7:0] v = 0;
            int np = 0, nn = 0, nc = 0;
            always @(posedge v[0]) np++;
            always @(negedge v[0]) nn++;
            always @(v[3:2]) nc++;
            initial begin
                #2 v[0] = 1; v[0] = 0;
                #1 $display("%0d %0d %0d", np, nn, nc);
                v[3:2] = 2'b11; v[3:2] = 2'b00;
                #1 $display("%0d %0d %0d", np, nn, nc);
                v[1] = 1; v[1] = 0; v[7:4] = 4'hf; v[7:4] = 4'h0;
                #1 $display("%0d %0d %0d", np, nn, nc);
            end
        endmodule
    )") == "1 1 0\n1 1 1\n1 1 1\n");
}

// LRM 9.4.2. A string's value is its characters (6.16), a class handle's the object it names (8.4).
TEST_CASE("a nonblocking update to an equal value is no event, for whole objects and other types") {
    struct Row {
        const char *y, *read, *same, *diff;
    };
    const Row rows[] = {
        { "string y;", "t", "t <= txt;", "t <= other;" },
        { "string y;", "ta[i]", "ta[i] <= txt;", "ta[i] <= other;" },
        { "string y;", "b.t", "v.t <= txt;", "v.t <= other;" },
        { "C y;", "h", "h <= p;", "h <= o;" },
        { "C y;", "ha[i]", "ha[i] <= p;", "ha[i] <= o;" },
        { "C y;", "b.h", "v.h <= p;", "v.h <= o;" },
        { "real y;", "ra[i]", "ra[i] <= 1.5;", "ra[i] <= 2.5;" },
        { "logic [2:0] y;", "s.a", "s <= c;", "c.a = 2; s <= c;" },
        { "logic [2:0] y;", "s.a", "s <= #1 c;", "c.a = 2; s <= #1 c;" },
        { "logic [2:0] y;", "s.a", "s <= @e c; #1 -> e;", "c.a = 2; s <= @e c; #1 -> e;" },
        { "logic [2:0] y;", "r[i].a", "r[i] <= c;", "c.a = 2; r[i] <= c;" },
        { "logic [2:0] y;", "b.s.a", "v.s <= c;", "c.a = 2; v.s <= c;" },
        { "real y;", "ra[i]", "ra[i] <= #1 1.5;", "ra[i] <= #1 2.5;" },
        { "C y;", "hs.h", "hs <= #1 hc;", "hc.h = o; hs <= #1 hc;" },
        { "logic [2:0] y;", "r[i].a", "r[i] <= #1 c;", "c.a = 2; r[i] <= #1 c;" },
        // Beyond the first word of the value.
        { "wide_t y;", "wm[i]", "wm[i] <= 0;", "wm[i][100] <= 1;" },
        { "wide_t y;", "wm[i]", "wm[i] <= #1 0;", "wm[i][100] <= #1 1;" },
        { "wide_t y;", "wr[i].w", "wr[i].w <= 'x;", "wr[i].w[100] <= 'z;" },
        { "wide_t y;", "wr[i].w", "wr[i].w <= #1 'x;", "wr[i].w[100] <= #1 'z;" },
        // The last update of the step changes nothing.
        { "logic [7:0] y;", "m[0]", "m[0] <= 1; m[1] <= 2;", "m[0] <= 9; m[1] <= 2;" },
        { "logic [7:0] y;", "m[0]", "m[0] <= #1 1; m[1] <= #1 2;", "m[0] <= #1 9; m[1] <= #1 2;" },
        { "logic [2:0] y;", "r[i].a", "r[i].a <= 1; r[i].b <= 7;", "r[i].a <= 2; r[i].b <= 7;" },
        { "logic [2:0] y;", "r[i].a", "r[i].a <= #1 1; r[i].b <= #1 7;", "r[i].a <= #1 2; r[i].b <= #1 7;" },
        { "string y;", "ms.t", "ms <= mc;", "mc.t = \"y\"; ms <= mc;" },
        { "C y;", "ms.h", "ms <= mc;", "mc.h = o; ms <= mc;" },
        { "logic [7:0] y;", "m[0]", "m <= mm;", "mm[0] = 9; m <= mm;" },
        { "logic [7:0] y;", "m[0]", "m <= #1 mm;", "mm[0] = 9; m <= #1 mm;" },
        { "logic [7:0] y;", "m[0]", "{m[0], m[1]} <= 16'h0102;", "{m[0], m[1]} <= 16'h0902;" },
        { "logic [7:0] y;", "b.m[0]", "v.m <= mm;", "mm[0] = 9; v.m <= mm;" },
    };
    for (const Row& row : rows) {
        const std::string out = run_capture(std::string(R"(
            class C; int x; endclass
            typedef struct { logic [2:0] a; int b; logic [7:0] w [2]; } st_t;
            typedef struct { int n; string t; C h; } mt_t;
            typedef struct { bit [2:0] a; C h; } ht_t;
            typedef logic [127:0] wide_t;
            typedef struct { bit [2:0] a; wide_t w; } wt_t;
            interface ifc; logic [7:0] m [2]; st_t s; string t; C h; endinterface
            module top;
              ifc b(); virtual ifc v = b;
              string t, txt, other, ta [2];
              C h, p, o, ha [2];
              real ra [2];
              st_t s, c, r [2];
              mt_t ms, mc;
              ht_t hs, hc;
              wide_t wm [2]; wt_t wr [2];
              logic [7:0] m [2], mm [2];
              event e; int i = 1, n, n0;
              )") + row.y + R"(
              always @* begin y = )" + row.read +
                                            R"(; n++; end
              initial begin
                p = new; o = new;
                t = "the same text, too long to be stored inline: A";
                txt = {"the same text, too long ", "to be stored inline: A"};
                other = {"the same text, too long ", "to be stored inline: B"};
                ta[1] = t; b.t = t;
                h = p; ha[1] = p; b.h = p;
                ra[1] = 1.5; wm[1] = 0; hs = '{1, p}; hc = '{1, p};
                s = '{1, 7, '{1, 2}}; c = '{1, 7, '{1, 2}}; r[1] = s; b.s = s;
                ms = '{1, "x", p}; mc = '{1, "x", p};
                m = '{1, 2}; mm = '{1, 2}; b.m = m;
                #1 n0 = n;
                )" + row.same + R"(
                #2 $write("%0d ", n - n0);
                n0 = n;
                )" + row.diff + R"(
                #2 $display("%0d", n - n0);
              end
            endmodule)");
        CHECK_MESSAGE(out == "0 1\n", row.same << " gave " << out);
    }
}

// LRM 4.5, 4.6 b), 10.4.2: each update is an event of its own, compared with the value the target
// has when it is performed.
TEST_CASE("whether a nonblocking update is a change is decided when it is performed") {
    for (const std::string t : { "x", "m[0]", "r[i].f" }) {
        const std::string out = run_capture(R"(
            typedef struct { logic [7:0] f; int g; } st_t;
            module top;
              logic [7:0] x, y, m [2]; st_t r [2];
              int i = 1, n, n0;
              always @* begin y = )" + t + R"(; n++; end
              initial begin
                )" + t + R"( = 0;
                #1 n0 = n; )" + t + " <= 0; " +
                                            t + R"( = 6;
                #1 $write("%0d", n - n0);
                n0 = n; )" + t + " <= #2 0; #1 " +
                                            t + R"( = 6;
                #2 $write(" %0d", n - n0);
                n0 = n; )" + t + " <= 6; " + t +
                                            R"( = 6;
                #1 $display(" %0d", n - n0);
              end
            endmodule)");
        CHECK_MESSAGE(out == "2 2 1\n", t << " gave " << out);
    }
}

TEST_CASE("an array element that nonblocking updates change and change back wakes its readers") {
    for (const std::string t : { "m[0]", "r[i].f" }) {
        for (const std::string control : { "", "#1" }) {
            const std::string out = run_capture(R"(
                typedef struct { logic [7:0] f; int g; } st_t;
                module top;
                  logic [7:0] y, m [2]; st_t r [2];
                  int i = 1, n, n0;
                  always @* begin y = )" + t + R"(; n++; end
                  initial begin
                    )" + t + R"( = 0;
                    #1 n0 = n; )" + t + " <= " + control +
                                                " 1; " + t + " <= " + control + R"( 0;
                    #2 $display("%b", n > n0);
                  end
                endmodule)");
            CHECK_MESSAGE(out == "1\n", t << " <= " << control << " gave " << out);
        }
    }
}

// LRM 4.6 b): nonblocking updates are performed in the order their statements were executed. Here
// `a | b` is 1 after each, whatever order the simulator keeps the two variables in.
TEST_CASE("a wait on two operands does not see an order of updates that did not happen") {
    CHECK(run_capture(R"(
        module m;
            logic a = 1, b = 0, c = 0, d = 1;
            int n, k;
            always @(a | b) n++;
            always @(c | d) k++;
            initial begin
                #1 b <= 1; a <= 0; c <= 1; d <= 0;
                #1 $display("%0d %0d", n, k);
            end
        endmodule
    )") == "0 0\n");
}
=======
>>>>>>> origin/main
