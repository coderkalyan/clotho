#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::reject;
using test::run_capture;

// `wait` and `@` over expressions whose value lives in objects (LRM 9.4.2, 9.4.3):
// a method call, an expression of several properties, a built-in class's state.
//
// 9.4.2: "Changing the value of object data members, aggregate elements, or the size
// of a dynamically sized array referenced by a method or function shall cause the
// event expression to be reevaluated", and "A change of value in any operand of the
// expression without a change in the result of the expression shall not be detected
// as an event."
//
// No oracle: iverilog 13 stops at `wait (f())` with an internal error and does not
// take a method call or a class property in an event expression. Each expected line
// is the clause applied to the stores the design makes, and each waiter's event
// falls in a time step of its own, so no line depends on the order two processes
// woken together run in.

// A virtual call runs the method of the object's class, and a call through an
// interface class handle the implementing class's (LRM 8.20, 8.26): what the wait
// depends on is what that method reads, not what the method named at the call does.
TEST_CASE("wait on a virtual method depends on what the overriding method reads") {
    constexpr std::string_view src = R"(
        module m;
          interface class Probe;
            pure virtual function int level();
          endclass
          class Base implements Probe;
            int a;
            virtual function int level(); return a; endfunction
          endclass
          class Deriv extends Base;
            int b;
            virtual function int level(); return b; endfunction
          endclass
          Deriv d = new;
          Base  base;
          Probe probe;
          initial begin
            base  = d;
            probe = d;
            fork
              begin wait (base.level() == 5); $display("base %0t", $time); end
              begin wait (probe.level() == 7); $display("probe %0t", $time); end
            join_none
            #1 d.a = 5;
            #1 d.b = 5;
            #1 d.b = 7;
            #1 $display("done %0t", $time);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "base 2\nprobe 3\ndone 4\n");
}

// A function reads a module variable and a method a static property: both are
// signals, and a change of either re-evaluates the expression that calls it. Two of
// the processes wake in one time step, in an order the LRM leaves open (4.7).
TEST_CASE("wait and @ on a function depend on the variables the function reads") {
    constexpr std::string_view src = R"(
        module m;
          int g;
          class C;
            static int count;
            function int total(); return g + count; endfunction
          endclass
          function automatic int plain(); return g; endfunction
          C c = new;
          int total, waited, woken;
          initial begin
            fork
              begin wait (c.total() == 3); total = $time; end
              begin wait (plain() == 2); waited = $time; end
              begin @(plain()); woken = $time; end
            join_none
            #1 g = 2;
            #2 C::count = 1;
            #1 $display("total %0d wait %0d event %0d", total, waited, woken);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "total 3 wait 1 event 1\n");
}

// Threads forked at one statement wait on one list, each on the objects its own captured
// variable names and each against its own samples: a store that changes one thread's term
// leaves the others' alone.
TEST_CASE("@ over a list in threads forked at one statement") {
    constexpr std::string_view src = R"(
        module m;
          class C;
            int v;
            int w;
          endclass
          C objs[3];
          initial begin
            foreach (objs[i]) objs[i] = new;
            for (int i = 0; i < 3; i++) begin
              fork
                automatic int j = i;
                begin @(objs[j].v == 1 or objs[j].w); $display("obj %0d at %0t", j, $time); end
              join_none
            end
            #1 objs[2].v = 1;
            #1 objs[0].w = 5;
            #1 objs[1].v = 1;
            #1 $display("done");
          end
        endmodule
    )";
    CHECK(run_capture(src) == "obj 2 at 1\nobj 0 at 2\nobj 1 at 3\ndone\n");
}

// What a change of a `real` is (docs/LRM_NOTES.md, note 75, provisional): its bit
// pattern, for a plain `@(r)` and for a sampled wait alike. 0.0 to -0.0 is a change,
// a NaN stored again over the same NaN is not, and -0.0 to a NaN and back are. No
// oracle: the LRM does not decide it, and iverilog 13 sees no event on 0.0 to -0.0.
TEST_CASE("a real changes when its bit pattern does, for @(r) and a sampled wait") {
    constexpr std::string_view src = R"(
        class C; real r; function real get(); return r; endfunction endclass
        module m;
          real r, z, nan;
          C c;
          integer n_plain = 0, n_sampled = 0;
          initial begin
            z = 0.0; nan = z / z; r = 0.0; c = new; c.r = 0.0;
            fork
              forever begin @(r) n_plain++; end
              forever begin @(c.get()) n_sampled++; end
            join_none
            #1 r = -0.0;  c.r = -0.0;
            #1 r = nan;   c.r = nan;
            #1 r = nan;   c.r = nan;
            #1 r = -0.0;  c.r = -0.0;
            #1 $display("plain %0d sampled %0d", n_plain, n_sampled);
            $finish;
          end
        endmodule
    )";
    CHECK(run_capture(src) == "plain 3 sampled 3\n");
}

// What no process can sample is refused, where it used to be handed to a continuous
// process that read the handle once, before anything had assigned it, and never ran
// again. In a list with a signal or a named event the woken process cannot tell
// which member woke it; the control of a nonblocking assignment or trigger is a
// record, and a clocking event is a clock. A term that reads a property in a list
// or under `<= @` / `->> @` has a refusal of its own (lower_event_wait,
// refuse_detached_member_event); these are the ones that reach event_signal.
TEST_CASE("an event control over heap state that nothing can sample is refused") {
    constexpr std::string_view needle  = "supported only as a procedural `@`";
    constexpr std::string_view head    = R"(
        module m;
          class C;
            bit clk; int v;
            function int get(); return v; endfunction
          endclass
          C c = new;
          bit sysclk, a, x;
          event e;
          string s;
    )";
    const auto                 refused = [&](std::string_view item) {
        const std::string err = reject(std::string(head) + std::string(item) + "\nendmodule\n");
        CHECK_MESSAGE(err.find(needle) != std::string::npos, err);
    };
    SUBCASE("a list with a signal edge") {
        refused("initial begin @(c.get() or posedge sysclk); end");
        refused("always @(c.get() == 3 or posedge sysclk) x = 1;");
    }
    SUBCASE("a list with a named event") {
        refused("initial begin @(c.get() or e); end");
    }
    SUBCASE("the control of a nonblocking assignment") {
        refused("initial x <= @(c.get()) 1'b1;");
    }
    SUBCASE("the control of a nonblocking trigger") {
        refused("initial ->> @(c.get()) e;");
    }
    SUBCASE("a clocking block's event") {
        refused("clocking cb @(posedge c.get()); input a; endclocking");
        refused("clocking cb @(posedge c.clk); input a; endclocking");
    }
    SUBCASE("a covergroup's sampling event") {
        refused("covergroup cg @(posedge c.get()); coverpoint a; endgroup\ncg g = new;");
    }
    SUBCASE("a string expression in a list with a signal") {
        refused("initial begin @({s, \"/\"} or posedge sysclk); end");
    }
}

// -- Unpacked struct, union and fixed unpacked-array properties ---------------------
//
// LRM 9.4.2: "Changing the value of object data members, aggregate elements, or the
// size of a dynamically sized array referenced by a method or function shall cause
// the event expression to be reevaluated." An aggregate property is waited on as a
// container is: any store into it re-tests the wait, and `@` over an expression of
// it compares the value. A wait on one was refused, and a method that read one was
// accepted and never woken.

TEST_CASE("wait and @ on a member of a struct property and an element of an array property") {
    constexpr std::string_view src = R"(
        module m;
          typedef struct { int a; string name; int q[$]; } rec_t;
          typedef struct { rec_t inner; bit ok; } outer_t;
          typedef union { int i; shortint s; } num_t;
          class C;
            rec_t   r;
            outer_t o;
            num_t   u;
            int     arr [4];
            function int sum(); return arr[0] + arr[1] + arr[2] + arr[3]; endfunction
            function bit named(); return o.inner.name == "x"; endfunction
          endclass
          C c = new;
          int k = 3;
          initial begin
            fork
              begin wait (c.r.a == 3); $display("member at %0t", $time); end
              begin wait (c.arr[2] == 7); $display("element at %0t", $time); end
              begin wait (c.r.q.size() == 1); $display("nested queue at %0t", $time); end
              begin wait (c.sum() == 12); $display("method at %0t", $time); end
              begin wait (c.named()); $display("nested string at %0t", $time); end
              begin wait (c.u.i == 9); $display("union at %0t", $time); end
              begin @(c.arr[0] + c.arr[1]); $display("event at %0t", $time); end
            join_none
            #1 c.r.a = 3;
            #1 c.arr[2] = 7;
            #1 c.r.q.push_back(1);
            #1 c.arr[k] = 5;
            #1 c.o.inner.name = "x";
            #1 c.u.i = 9;
            #1 c.arr[1] = 0;
            #1 c.arr[0] = 4;
            #1 $display("end");
          end
        endmodule
    )";
    // The stores at 2, 4 and 7 into `arr` leave arr[0] + arr[1] at 0.
    CHECK(run_capture(src) == "member at 1\nelement at 2\nnested queue at 3\nmethod at 4\n"
                              "nested string at 5\nunion at 6\nevent at 8\nend\n");
}

// -- An event property read by a method ------------------------------------------------
//
// A method can read `triggered` of the event a property names on any object, so a
// wait on the method is re-tested when any event is triggered, and when the property
// is assigned another event.

TEST_CASE("wait on a method that compares an event property wakes when the property is assigned") {
    constexpr std::string_view src = R"(
        module m;
          event shared_ev;
          class C;
            event e;
            function bit merged(); return e == shared_ev; endfunction
          endclass
          C c = new;
          initial begin
            fork
              begin wait (c.merged()); $display("merged at %0t", $time); end
            join_none
            #3 c.e = shared_ev;
            #1 $display("end");
          end
        endmodule
    )";
    CHECK(run_capture(src) == "merged at 3\nend\n");
}

// LRM 9.7 over 9.4.3. A thread waiting on its own status is not woken by its own park:
// the condition is evaluated once, when the wait begins, and not again at the park.
TEST_CASE("a thread waiting on its own status is not woken by its own park") {
    constexpr std::string_view src = R"(
        module m;
          process me;
          int evals;
          function automatic process::state st(process h); evals++; return h.status(); endfunction
          initial begin
            me = process::self();
            wait (st(me) != process::RUNNING);
          end
          initial #5 $display("evals=%0d", evals);
        endmodule
    )";
    CHECK(run_capture(src) == "evals=1\n");
}

// A string variable a method reads is a value like any other (LRM 9.4.2, 9.4.3): a store of
// different characters changes it, a store of the same text does not. The stores are blocking
// and nonblocking, and the waiters sit on a function of a module string, of a class
// property, and on the string itself. Each waiter's wake falls in a time step of its own.
TEST_CASE("wait and @ on a function that reads a string variable wake when its characters change") {
    constexpr std::string_view src = R"(
        module m;
          string gs1 = "x", gs2 = "x", gs3 = "x";
          int n;
          class C;
            string s = "a";
            function bit is_b(); return s == "b"; endfunction
          endclass
          function automatic bit is_y1(); return gs1 == "y"; endfunction
          function automatic bit is_y2(); return gs2 == "y"; endfunction
          function automatic bit is_z3(); return gs3 == "z"; endfunction
          C c = new;
          always @(is_y2()) begin n++; $display("@ is_y2 %0t n=%0d", $time, n); end
          initial begin
            fork
              begin wait (is_y1()); $display("wait gs1 %0t", $time); end
              begin wait (c.is_b()); $display("wait prop %0t", $time); end
              begin wait (is_z3()); $display("wait nba %0t", $time); end
            join_none
            #5 gs1 = "x";
            #5 gs1 = "y";
            #5 gs2 = "y";
            #5 c.s = "b";
            #5 gs3 <= "z";
            #5 gs2 = "q";
            #1 $display("done %0t n=%0d", $time, n);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "wait gs1 10\n"
                              "@ is_y2 15 n=1\n"
                              "wait prop 20\n"
                              "wait nba 25\n"
                              "@ is_y2 30 n=2\n"
                              "done 31 n=2\n");
}

// What a method reads of an `event` property is `e.triggered` (LRM 15.5.3), which a trigger of
// the event the property names changes, whichever handle the trigger goes through (15.5.5.1
// merges handles) and whichever property names the event now (an assignment of the handle).
TEST_CASE("wait and @ on a method that reads an event property wake on a trigger or a new handle") {
    constexpr std::string_view src = R"(
        module m;
          class C;
            event e;
            function bit trig(); return e.triggered; endfunction
          endclass
          C a = new, b = new, d = new;
          event g, h;
          initial begin
            fork
              begin wait (a.trig()); $display("wait %0t", $time); end
              begin #10 @(a.trig()); $display("at %0t", $time); end
              begin #20 wait (d.trig()); $display("assigned %0t", $time); end
              begin #30 wait (b.trig()); $display("aliased %0t", $time); end
            join_none
            #5  -> a.e;
            #10 -> a.e;
            #10 -> g; d.e = g;
            #1  b.e = h;
            #9  -> h;
            #1 $display("done %0t", $time);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "wait 5\nat 15\nassigned 25\naliased 35\ndone 36\n");
}

// LRM 11.3.5 and 11.4.7: an operand that short circuiting skips is not evaluated, so a
// `wait` reads a member only where its condition does, and a null handle beside a guard
// is no error. 9.4.3: the wait resumes once the handle is assigned and the condition
// holds, whichever link of a chain of handles was assigned last.
TEST_CASE("wait reads a member only where its condition does") {
    constexpr std::string_view src = R"(
        module m;
          class N;
            int p;
            N n;
          endclass
          class C;
            N n;
            function bit ok(); if (n == null) return 0; return n.p == 4; endfunction
          endclass
          C c = new, deep;
          N a = new, b = new;
          bit sel;
          N h1, h2 = new;
          int calls;
          function automatic int get(N x); calls++; return x.p; endfunction
          int t1, t2, t3, t4, t5, t6, t7, t8;
          string at;
          initial begin
            fork
              begin wait (c.n != null && c.n.p == 4); t1 = int'($time); end
              begin wait (!(c.n == null || c.n.p != 4)); t2 = int'($time); end
              begin wait (!(c.n != null -> c.n.p != 4)); t3 = int'($time); end
              begin wait (c.n == null ? 0 : c.n.p == 4); t4 = int'($time); end
              begin wait (c.ok()); t5 = int'($time); end
              begin wait (c.n != null && get(c.n) == 4); t6 = int'($time); end
              forever begin @(c.n != null && c.n.p == 4); at = $sformatf("%s %0t", at, $time); end
              begin wait (deep != null && deep.n != null && deep.n.n != null && deep.n.n.p == 4); t7 = int'($time); end
              begin wait ((sel ? h1.p : h2.p) == 4); t8 = int'($time); end
            join_none
            #1 $display("calls %0d", calls);
            c.n = a; deep = new; h1 = new;
            #1 c.n = null; deep.n = new; h1.p = 4;
            #1 a.p = 4; deep.n.n = new; sel = 1;
            #1 c.n = b; deep.n.n.p = 4;
            #1 b.p = 4;
            #1 c.n = null;
            #1 $display("%0d %0d %0d %0d %0d %0d,%s, %0d %0d", t1, t2, t3, t4, t5, t6, at, t7, t8);
            $finish;
          end
        endmodule
    )";
    CHECK(run_capture(src) == "calls 0\n5 5 5 5 5 5, 5 6, 4 3\n");
}

// The same over handles held in a queue, a fixed array and an associative array, each
// empty or null when the wait begins (LRM 7.8.6, 7.10.1), and over an element an index
// picks, which moves when the index does (9.4.2). Waiting creates no element.
TEST_CASE("wait through handles in containers that hold none yet") {
    constexpr std::string_view src = R"(
        module m;
          class N; int p; endclass
          N q[$], arr[3], aa[string], pick[$];
          N a = new, b = new, x = new, y = new;
          int i;
          function automatic bit any();
            foreach (arr[k]) if (arr[k] != null && arr[k].p == 4) return 1;
            return 0;
          endfunction
          int tq, ta, taa, ti;
          initial begin
            pick.push_back(x);
            pick.push_back(y);
            fork
              begin wait (q.size() > 0 && q[0].p == 4); tq = int'($time); end
              begin wait (any()); ta = int'($time); end
              begin wait (aa.exists("k") && aa["k"].p == 4); taa = int'($time); end
              begin wait (pick[i].p == 4); ti = int'($time); end
            join_none
            #1 q.push_back(a); arr[2] = a; y.p = 4;
            #1 q.delete(); i = 1;
            #1 a.p = 4;
            #1 q.push_back(b);
            #1 b.p = 4; $display("num %0d", aa.num());
            #1 aa["k"] = a;
            #1 $display("%0d %0d %0d %0d", tq, ta, taa, ti);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "num 0\n5 3 6 2\n");
}

// A condition is evaluated as written, its calls included, once when the wait begins and
// once for each change, and nothing evaluates a call in it again to park. A thread killed
// while it waits takes its wait with it.
TEST_CASE("wait evaluates a call that yields a handle once for each test") {
    constexpr std::string_view src = R"(
        module m;
          class N; int p; endclass
          class C; N n; endclass
          C c = new;
          N a = new;
          int picks;
          function automatic N pick(); picks++; return a; endfunction
          initial begin
            wait (pick().p == 4);
            $display("picked %0d at %0t", picks, $time);
          end
          initial begin
            fork : waiter
              begin wait (c.n != null && c.n.p == 4); $display("not killed"); end
            join_none
            #2 disable waiter;
          end
          initial begin
            #1 a.p = 1;
            #2 c.n = new;
            #1 c.n.p = 4;
            #1 a.p = 4;
            #1 $display("done %0d", picks);
          end
        endmodule
    )";
    for (const bool stress : { false, true }) {
        ir::SimulationConfig config;
        config.gc_stress = stress;
        CHECK(run_capture(src, config) == "picked 3 at 5\ndone 3\n");
    }
}

// LRM 9.4.2 and 9.4.3: what a called function reads through a virtual interface is read by
// the expression that calls it, whether the handle is a variable of the module, a formal of
// the function, a property of an object or the interface the function itself belongs to.
// An instance the handles move to later is followed from then on (25.9).
TEST_CASE("wait and @ on a function that reads through a virtual interface") {
    constexpr std::string_view src = R"(
        interface I;
          int a;
          function int get(); return a; endfunction
        endinterface
        module m;
          I i0(), i1();
          virtual I v = i0;
          virtual I vs[2];
          class B;
            virtual function int rd(); return 0; endfunction
            function int outer(); return rd(); endfunction
          endclass
          class D extends B;
            virtual I v;
            virtual function int rd(); return v.a; endfunction
          endclass
          D d = new;
          B b;
          function int f(); return v.a; endfunction
          function automatic int g(); int t = v.a; return t; endfunction
          function int nest(); return f(); endfunction
          function int h(virtual I x); return x.a; endfunction
          function automatic int sum();
            int s = 0;
            foreach (vs[k]) if (vs[k] != null) s += vs[k].a;
            return s;
          endfunction
          int t[9];
          string at;
          initial begin
            d.v = i0; b = d; i1.a = 1;
            fork
              begin wait (f() == 3); t[0] = int'($time); end
              begin wait (g() == 3); t[1] = int'($time); end
              begin wait (nest() == 3); t[2] = int'($time); end
              begin wait (h(v) == 3); t[3] = int'($time); end
              begin wait (v.get() == 3); t[4] = int'($time); end
              begin wait (b.rd() == 3); t[5] = int'($time); end
              begin wait (b.outer() == 3); t[6] = int'($time); end
              begin wait (sum() == 3); t[7] = int'($time); end
              forever begin @(f()); at = $sformatf("%s %0t", at, $time); end
              begin @(v.get()); t[8] = int'($time); end
            join_none
            #1 i0.a = 1;
            #1 v = i1; d.v = i1;
            #1 i1.a = 3;
            #1 i0.a = 5;
            #1 vs[1] = i1;
            #1 $display("%p,%s", t, at);
            $finish;
          end
        endmodule
    )";
    CHECK(run_capture(src) == "'{3, 3, 3, 3, 3, 3, 3, 5, 1}, 1 3\n");
}

// LRM 9.4.2.2: `@*` waits on every variable its statement reads. In a method that is the
// properties of the object too, named alone, through `this` or through `super`, and what
// is read through them; a change of a property of another object or of what only a called
// function reads (9.2.2.2.2) does not wake it. A handle an assignment goes through is
// waited on, as for a handle in a module variable (docs/LRM_NOTES.md, note 57).
TEST_CASE("@* in a class method waits on the properties its statement reads") {
    constexpr std::string_view src = R"(
        interface I; int a; endinterface
        module m;
          I i0(), i1();
          class N; int p; endclass
          class Base; N bn = new; endclass
          class C extends Base;
            N bn = new;
            N n = new, z, w = new;
            virtual I v;
            int q, r, c1, other;
            string log;
            function int lone(); return other; endfunction
            task run();
              int y1, y2, y3, y4, y6;
              fork
                forever begin @* y1 = q + m.g; log = $sformatf("%s q%0t", log, $time); end
                forever begin @* begin y2 = this.n.p; end log = $sformatf("%s n%0t", log, $time); end
                forever begin @* y3 = super.bn.p; log = $sformatf("%s b%0t", log, $time); end
                forever begin @* y4 = v.a; log = $sformatf("%s v%0t", log, $time); end
                forever begin @* y6 = lone(); log = $sformatf("%s e%0t", log, $time); end
                forever begin @* w.p = r; log = $sformatf("%s l%0t", log, $time); end
                forever begin @* c1 = z == null ? 0 : z.p; log = $sformatf("%s z%0t", log, $time); end
              join_none
            endtask
          endclass
          int g;
          C c = new, d = new;
          N nn = new;
          Base up;
          initial begin
            c.v = i0; i1.a = 1; up = c; nn.p = 5;
            c.run();
            #1 c.q = 1;
            #1 d.q = 1;
            #1 c.n.p = 1;
            #1 c.n = nn;
            #1 nn.p = 6;
            #1 up.bn.p = 1;
            #1 i0.a = 1;
            #1 c.v = i1;
            #1 i0.a = 2;
            #1 i1.a = 2;
            #1 c.other = 1;
            #1 c.q = 1;
            #1 c.w = new;
            #1 c.r = 1;
            #1 c.z = new;
            #1 c.z.p = 2;
            #1 g = 1;
            #1 c.bn.p = 1;
            #1 $display("%s", c.log);
            $finish;
          end
        endmodule
    )";
    CHECK(run_capture(src) == " q1 n3 n4 n5 b6 v7 v8 v10 l13 l14 z15 z16 q17\n");
}

// A function a wait calls keeps its locals while it picks a handle, a member declared in a
// generate block of an interface is read like any other, and a `wait` in a `randsequence`
// code block is a wait like any other.
TEST_CASE("wait on a call through a handle and in a randsequence block") {
    constexpr std::string_view src = R"(
        interface I;
          int a;
          if (1) begin : g int z; end
          function int get(); return a; endfunction
          function int deep(); return g.z; endfunction
        endinterface
        module m;
          I i0();
          virtual I v = i0;
          virtual I vs[1];
          class N; int p; N n; endclass
          N c = new;
          function automatic int f();
            int x = 1, y = 2, r = vs[0].get();
            return x * 100 + y * 10 + r;
          endfunction
          int t1, t2, t3;
          initial begin
            vs[0] = i0;
            fork
              begin wait (f() == 123); t1 = int'($time); end
              begin wait (v.deep() == 3); t2 = int'($time); end
              randsequence (s)
                s : { wait (c.n != null && c.n.p == 4); t3 = int'($time); };
              endsequence
            join_none
            #1 c.n = new;
            #1 i0.a = 3; i0.g.z = 3; c.n.p = 4;
            #1 $display("%0d %0d %0d %0d", f(), t1, t2, t3);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "123 2 2 2\n");
}

// LRM 9.2.2.2.1: a call the block skips is no error, what a called function writes is left
// out of the sensitivity only for the instance it writes, and the call that picks a handle
// is made once for each run of the block.
TEST_CASE("always_comb over calls through handles that it may not make") {
    constexpr std::string_view src = R"(
        interface I;
          int a;
          function int get(); return a; endfunction
          function void put(int x); a = x; endfunction
        endinterface
        interface J;
          int a;
          function int get(); return a; endfunction
        endinterface
        module m;
          I i0(), i1();
          J j0();
          virtual I v0 = i0, v1 = i1;
          virtual J vs[1];
          class C; virtual I v; endclass
          C c;
          int x = 7, y, z, w, n, t;
          function automatic int nx(); n++; return 0; endfunction
          always_comb if (c != null) y = c.v.get(); else y = -1;
          always_comb begin v0.put(x); z = v1.get(); end
          always_comb w = vs[nx()].get() + t;
          initial begin
            vs[0] = j0;
            #1 i1.a = 5;
            #1 t = 1;
            #1 $display("%0d %0d %0d %0d", y, z, w, n);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "-1 5 1 2\n");
}

// A handle a callee reaches through the object it runs on, or through an argument, is
// followed where the waiting code can name it: a change in another instance wakes
// nothing that reads this one. A recursive function still ends.
TEST_CASE("wait and @ follow the instance a method or a formal reads through") {
    constexpr std::string_view src = R"(
        interface I; int a; endinterface
        module m;
          I i0(), i1();
          class Cfg;
            virtual I v;
            function int get(); return this.v.a; endfunction
          endclass
          class D;
            Cfg cfg;
            function int mine(); return cfg.get(); endfunction
            task run(); wait (this.mine() == 3); m.own = int'($time); endtask
          endclass
          D d = new;
          Cfg c = new;
          int y, runs, at, own, deep;
          function int f(virtual I x); return x.a; endfunction
          function automatic int depth(virtual I x, int n); return n == 0 ? x.a : depth(x, n - 1); endfunction
          always_comb begin runs++; y = f(i0); end
          initial begin
            c.v = i0; d.cfg = c;
            fork
              d.run();
              begin @(c.get()); at = int'($time); end
              begin wait (depth(c.v, 2) == 3); deep = int'($time); end
            join_none
            #1 i1.a = 3;
            #1 i0.a = 3;
            #1 $display("%0d %0d %0d %0d %0d", at, own, deep, y, runs);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "2 2 2 3 2\n");
}

// The receiver of a call is evaluated as written: once for each test, and not at all where
// the condition skips it (LRM 11.3.5), though the method reads through it. The iterator
// of a `with` clause passed to a function holds nothing where the process parks.
TEST_CASE("wait evaluates the receiver of a method as written") {
    constexpr std::string_view src = R"(
        interface I; int a; endinterface
        module m;
          I i0(), i1();
          virtual I vs[$];
          class C;
            virtual I v;
            function int rd(); return v.a; endfunction
          endclass
          class H; C arr[1]; endclass
          H h;
          C q[$], c = new;
          function automatic int get(virtual I x); return x.a; endfunction
          int t1, t2, t3;
          initial begin
            c.v = i0; vs.push_back(i0); vs.push_back(i1);
            q.push_back(c); q.push_back(c);
            fork
              begin @(q.pop_front().rd()); t1 = int'($time); end
              begin wait (h != null && h.arr[0].rd() == 3); t2 = int'($time); end
              begin wait (vs.sum() with (get(item)) == 3); t3 = int'($time); end
            join_none
            #1 h = new; h.arr[0] = c; $display("%0d", q.size());
            #1 i0.a = 3;
            #1 $display("%0d %0d %0d", t1, t2, t3);
          end
        endmodule
    )";
    CHECK(run_capture(src) == "1\n2 2 2\n");
}
