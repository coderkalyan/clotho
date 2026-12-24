#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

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

namespace {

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

std::string lower_error(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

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
        const std::string err = lower_error(std::string(head) + std::string(item) + "\nendmodule\n");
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
