#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors string_test.cpp). Expectations
// below are cross-checked against iverilog where its class support suffices;
// iverilog 13 rejects handle comparison, nested member paths, and
// self-references (see docs/design/classes.md).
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

std::string fails(std::string_view source) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

// A single object: allocate with `new`, run the constructor, read/write a field
// through the handle (LRM 8.4/8.7). Cross-checked vs iverilog.
TEST_CASE("class new, constructor, field read/write") {
    constexpr std::string_view src = R"(
        module m;
            class Packet;
                int addr;
                int data;
                function new(int a); addr = a; data = 0; endfunction
            endclass
            initial begin
                Packet p;
                p = new(5);
                p.data = 7;
                $display("%0d %0d", p.addr, p.data);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "5 7\n");
}

// Reference semantics (LRM 8.6): `h2 = h1` copies the handle, not the object, so a
// write through one handle is visible through the other. The single most important
// test distinguishing a class handle from the deep-copy handle types. iverilog
// cannot compare handles in the same test.
TEST_CASE("handle assignment shares the object") {
    constexpr std::string_view src = R"(
        module m;
            class C; int f; endclass
            initial begin
                C h1, h2;
                h1 = new();
                h2 = h1;
                h1.f = 5;
                $display("%0d", h2.f);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "5\n");
}

// null literal, identity `==` / `!=` (LRM 8.4).
TEST_CASE("null and handle identity") {
    constexpr std::string_view src = R"(
        module m;
            class C; int f; endclass
            initial begin
                C a, b, n;
                a = new();
                b = a;
                $display("%b %b %b %b", a == b, a != n, n == null, a == null);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 1 0\n");
}

// The object a method is called on is read by the call, so a wait (9.4.3) and an `@*`
// (9.4.2.2: every variable the statement reads) that call a method are sensitive to the
// handle variable: pointing it at another object runs them again. An always_comb is not:
// "References to class objects and method calls of class objects do not add anything to
// the sensitivity list of an always_comb" (9.2.2.2.1). iverilog 13 runs the always_comb
// again (x=6, as does the pre-change binary), against the clause; the expectation is the
// clause's, as decided.
TEST_CASE("a method call is sensitive to the handle it is called on in @* and wait, not in an always_comb") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                int v;
                function new(int v); this.v = v; endfunction
                function int get(); return v; endfunction
            endclass
            C a = new(1), b = new(5), c = a;
            int x, y;
            always_comb x = c.get() + 1;
            always @* y = c.get() + 1;
            initial begin
                fork
                    begin wait (c.get() == 5); $display("wait %0t", $time); end
                join_none
                #1 $display("x=%0d y=%0d", x, y);
                c = b;
                #1 $display("x=%0d y=%0d", x, y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "x=2 y=0\nwait 1\nx=2 y=6\n");
}

// 9.2.2.2.1 again: an always_comb or always_latch takes from a method call of a class
// object only the contributions of its argument expressions. Not the handle it is called
// on, and not what the method's body reads (g): they are no variable the block reads, they
// are inside the call. `k` is an argument and does wake the block, which then calls the
// method on the object `c` names by then. iverilog 13 runs the blocks again on `c = b`
// (6 2 5 6) and on `g = 5` (6 6 5 6), against the clause; the expectation is the clause's,
// as decided.
TEST_CASE("an always_comb takes only the arguments of a method call of a class object") {
    constexpr std::string_view src = R"(
        module m;
            int g = 1, k = 0;
            class C;
                int v;
                function new(int v); this.v = v; endfunction
                function int get(); return v; endfunction
                function int get_g(); return g; endfunction
                function int add(int n); return v + n; endfunction
            endclass
            C a = new(1), b = new(5), c = a;
            int x, y, z, w;
            bit en = 1;
            always_comb x = c.get() + 1;
            always_comb y = c.get_g() + 1;
            always_comb z = c.add(k);
            always_latch if (en) w = c.get() + 1;
            initial begin
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
                c = b;
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
                g = 5;
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
                k = 10;
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
                en = 0;
                #1 en = 1;
                #1 $display("%0d %0d %0d %0d", x, y, z, w);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 2 1 2\n2 2 1 2\n2 2 1 2\n2 2 15 2\n2 2 15 6\n");
}

// Self-referential property (a handle to the enclosing class) + nested member path
// (LRM 8.4). Reference semantics make the cycle trivial (a property is a pointer).
// iverilog rejects both the self-reference and `a.next.val`.
TEST_CASE("self-referential class and nested member path") {
    constexpr std::string_view src = R"(
        module m;
            class Node; int val; Node next; endclass
            initial begin
                Node a, b;
                a = new(); b = new();
                a.val = 10; b.val = 20;
                a.next = b;
                a.next.val = 99;
                $display("%0d %0d %b", a.next.val, b.val, a.next == null);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "99 99 0\n");
}

// Non-static property default initializers run at construction, in declaration
// order, before the constructor body (LRM 8.8) — for scalars and strings, and with
// or without an explicit constructor.
TEST_CASE("property default initializers") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int x = 100;
                string s = "ctr";
                int y = 200;
            endclass
            class B;
                int a = 7;
                int b;
                function new(); b = 9; endfunction
            endclass
            initial begin
                A o; B q;
                o = new(); q = new();
                $display("%0d %s %0d", o.x, o.s, o.y);
                $display("%0d %0d", q.a, q.b);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "100 ctr 200\n7 9\n");
}

// A property declaration initializer may CALL a method of the same class: LRM 8.7
// runs those initializers as part of construction ("each property defined in the
// class shall be initialized to its explicit default value"), so `this` is in scope
// and a bare `f()` is an ordinary method call on the object being constructed.
// `y = g()` also pins the ordering: g reads `x`, which the preceding initializer
// already stored, so 3 + 4 rather than 0 + 4.
TEST_CASE("property initializer calling a method of the same class") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                int a = f();
                int x = 3;
                int y = g();
                function int f(); return 7; endfunction
                function int g(); return x + 4; endfunction
            endclass
            initial begin
                C o;
                o = new();
                $display("%0d %0d %0d", o.a, o.x, o.y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7 3 7\n");
}

// The handle such an initializer calls through is the object UNDER CONSTRUCTION, not
// whatever `this` the enclosing scope happens to have. Here the `new` sits inside
// Maker's method, so Maker's own `this` is live at the call site; C::g must still
// read C's `x` (3), never Maker's same-named property (100).
TEST_CASE("property initializer method call from inside another object's method") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                int x = 3;
                int y = g();
                function int g(); return x + 4; endfunction
            endclass
            class Maker;
                int x = 100;
                function C make();
                    C c;
                    c = new();
                    return c;
                endfunction
            endclass
            initial begin
                Maker mk;
                C o;
                mk = new();
                o = mk.make();
                $display("%0d %0d", o.x, o.y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 7\n");
}

// The same rule for a property initializer that READS a sibling property instead
// of calling a method (LRM 8.7: the initializer runs during construction, so a
// bare name is `this`-relative to the object being built). Both constructions
// are exercised, because they used to fail differently: at module scope the read
// had no frame `this` at all and died as an unknown signal, while inside Maker's
// method it silently read MAKER's `a` and printed 101. iverilog 13 prints 5/6 for
// both.
TEST_CASE("property initializer reading a sibling property of the same object") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                int a = 5;
                int b = a + 1;
            endclass
            class Maker;
                int a = 100;
                function C make();
                    C c;
                    c = new();
                    return c;
                endfunction
            endclass
            initial begin
                Maker mk;
                C direct, viamk;
                mk = new();
                direct = new();
                viamk = mk.make();
                $display("%0d %0d %0d %0d", direct.a, direct.b, viamk.a, viamk.b);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "5 6 5 6\n");
}

// Methods: implicit and explicit `this`, one method calling another, and recursion
// (LRM 8.11). Cross-checked vs iverilog.
TEST_CASE("methods: this, method-to-method, recursion") {
    constexpr std::string_view src = R"(
        module m;
            class Counter;
                int count = 100;
                function void inc(); count = count + 1; endfunction
                function void inc2(); inc(); inc(); endfunction
                function int get(); return this.count; endfunction
                function int fact(int n);
                    if (n <= 1) return 1;
                    return n * fact(n - 1);
                endfunction
            endclass
            initial begin
                Counter c;
                c = new();
                c.inc();
                c.inc2();
                $display("%0d %0d %0d", c.get(), c.count, c.fact(5));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "103 103 120\n");
}

// A task method blocks and mutates through `this`; a handle passed to a free
// function is passed by value (the pointer), so the callee sees the same object.
// Cross-checked vs iverilog.
TEST_CASE("task method and handle as a function argument") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                int v;
                task set(int x); v = x; endtask
            endclass
            function automatic int peek(C h); return h.v; endfunction
            initial begin
                C c;
                c = new();
                c.set(42);
                $display("%0d", peek(c));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "42\n");
}

// A 4-state property powers on X (LRM 8.8 default init); a 2-state property powers
// on 0.
TEST_CASE("property power-on defaults by domain") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                logic [7:0] g;
                int i;
            endclass
            initial begin
                C c;
                c = new();
                $display("%h %0d", c.g, c.i);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx 0\n");
}

// -- Single inheritance (LRM 8.13), Phase 2 --
// Prefix layout: base properties are laid first, so an inherited property keeps
// its base-relative field index and an upcast is the same pointer. Non-virtual
// methods bind statically. super.new / super.method run against the same object.
// iverilog's class support cannot resolve inherited methods from a derived
// method body.

// Inherited field + own field, an inherited method run on a derived object, and
// a non-virtual override selected by the STATIC handle type (the reference test
// distinguishing non-virtual binding from dispatch, docs/design/classes.md):
// `bh` points at the derived object yet `bh.who()` calls Base::who.
TEST_CASE("class inheritance: fields, inherited method, non-virtual override") {
    constexpr std::string_view src = R"(
        module m;
            class Base;
                int a;
                function new(int x); a = x; endfunction
                function int f(); return a + 1; endfunction
                function int who(); return 100; endfunction
            endclass
            class Derived extends Base;
                int b;
                function new(int x, int y); super.new(x); b = y; endfunction
                function int who(); return 200; endfunction
                function int sum(); return f() + b + super.who(); endfunction
            endclass
            initial begin
                Derived d = new(5, 7);
                Base    bh = d;
                $display("%0d %0d %0d %0d %0d %0d %0d",
                         d.a, d.b, d.f(), d.who(), bh.who(), d.sum(), bh.a);
            end
        endmodule
    )";
    // a=5 b=7 f=6 d.who=200 bh.who=100 sum=6+7+100=113 upcast a=5
    CHECK(run_capture(src) == "5 7 6 200 100 113 5\n");
}

// Three-level chain with an implicit (constructor-less) middle class, chained
// property defaults, and a constructor body that observes its own default
// (A::new does a=a+1 over the default 11 -> 12). Exercises the implicit no-arg
// base construction emitted at the constructor entry.
TEST_CASE("class inheritance: multi-level chain, implicit ctor, chained defaults") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int a = 11;
                function new(); a = a + 1; endfunction
                function int ga(); return a; endfunction
            endclass
            class B extends A;
                int b = 22;
                function int gb(); return b; endfunction
            endclass
            class C extends B;
                int c = 33;
                function new(int z); super.new(); c = z; endfunction
                function int total(); return ga() + gb() + c; endfunction
            endclass
            initial begin
                C obj = new(99);
                A up  = obj;
                $display("%0d %0d %0d %0d %0d",
                         obj.a, obj.b, obj.c, obj.total(), up.ga());
            end
        endmodule
    )";
    // a=12 b=22 c=99 total=12+22+99=133 up.ga()=12 (shared object via upcast)
    CHECK(run_capture(src) == "12 22 99 133 12\n");
}

// `extends Base(args)` clause form (LRM 8.15): the base constructor is invoked
// from the extends clause (class scope, so a constant / param, not a ctor
// formal), both when the derived class has its own constructor and when it does
// not.
TEST_CASE("class inheritance: extends-args base constructor") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int a;
                function new(int x); a = x * 10; endfunction
                function int ga(); return a; endfunction
            endclass
            class B2 extends A(7);
                int c = 5;
            endclass
            class B3 extends A(9);
                int d;
                function new(int q); d = q; endfunction
            endclass
            initial begin
                B2 y = new();
                B3 z = new(4);
                $display("%0d %0d %0d %0d", y.ga(), y.c, z.ga(), z.d);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "70 5 90 4\n");
}

// Reference semantics survive an upcast: a write through the derived handle is
// visible through a base handle to the same object (LRM 8.6 shared object).
TEST_CASE("class inheritance: upcast shares the object") {
    constexpr std::string_view src = R"(
        module m;
            class Base; int a; endclass
            class Derived extends Base; int b; endclass
            initial begin
                Derived d = new();
                Base    bh = d;
                d.a = 9;
                bh.a = bh.a + 1;
                $display("%0d %0d", d.a, bh.a);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "10 10\n");
}

// -- Static members (LRM 8.9), Phase 2 --
// A static property is one slot shared across all instances (and inherited by
// derived classes), initialized once at time zero, reachable as `obj.p`, `C::p`,
// or a bare `p` in a static method.
TEST_CASE("class static property: shared slot, inherited, all access forms") {
    constexpr std::string_view src = R"(
        module m;
            class Counter;
                static int count = 0;
                int id;
                function new(); count = count + 1; id = count; endfunction
                static function int get_count(); return count; endfunction
            endclass
            class Derived extends Counter;
                int extra;
            endclass
            initial begin
                Counter a = new();
                Counter b = new();
                Derived c = new();
                Counter::count = Counter::count + 100;
                $display("%0d %0d %0d %0d %0d %0d",
                         a.id, b.id, c.id, a.count, Counter::count, Counter::get_count());
            end
        endmodule
    )";
    // ids 1 2 3 (shared, inherited); then count 3->103 read three ways
    CHECK(run_capture(src) == "1 2 3 103 103 103\n");
}

// A static property of a class that is never instantiated still initializes once
// (eagerly, in PreInit); `local`/`static const` carry no runtime obligation.
TEST_CASE("class static property: no instance, const, local") {
    constexpr std::string_view src = R"(
        module m;
            class Config;
                static int limit = 42;
                static const int MAX = 99;
                local static int secret = 7;
                static function int reveal(); return secret; endfunction
            endclass
            initial begin
                Config::limit = Config::limit + 1;
                $display("%0d %0d %0d", Config::limit, Config::MAX, Config::reveal());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "43 99 7\n");
}

// A static property's initializer runs once in PreInit (LRM 8.9: "fileID shall be
// created and initialized once") whatever its type: an unpacked struct and an
// unpacked array take the same element-wise aggregate store a module-level
// declaration initializer does, a queue / dynamic array build their handles, and a
// string assigns whole. Reading the elements back proves each handle was allocated
// to the right length, not bit-blasted.
TEST_CASE("class static property: aggregate and container initializers") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int a; int b; } P;
            class C;
                static int arr[4] = '{1,2,3,4};
                static string s = "hi";
                static P st = '{11,22};
                static int q[$] = '{5,6};
                static int d[] = '{7,8,9};
            endclass
            initial begin
                C o;
                o = new();
                $display("%0d %0d %0d %0d %s", C::arr[0], C::arr[1], C::arr[2], C::arr[3], C::s);
                $display("%0d %0d %0d %0d %0d %0d %0d",
                         C::st.a, C::st.b, C::q[0], C::q[1], C::d[0], C::d[1], C::d[2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 2 3 4 hi\n11 22 5 6 7 8 9\n");
}

// -- Eager static property initialization (LRM 6.21 / 8.9) --
// LRM 6.21: the explicit `static` keyword marks "the user's intent of executing
// that initialization only once at the beginning of simulation"; LRM 8.9 lets a
// static property be used "without creating an object of that type". Together:
// the initializer runs at time zero whether or not anything ever reads the
// property or constructs the class. Every expectation below is Verilator 5.050's
// (iverilog cannot parse the package form).

// The measured program: an initializer whose only purpose is its side effect, on
// a property NOTHING reads. Lazily-on-access this printed count=0.
TEST_CASE("class static property: side-effect initializer runs with no reader") {
    constexpr std::string_view src = R"(
        package p;
            int log[$];
            function bit reg_it(); log.push_back(1); return 1; endfunction
            class C; static bit done = reg_it(); endclass
        endpackage
        module top; import p::*; initial $display("count=%0d", log.size()); endmodule
    )";
    CHECK(run_capture(src) == "count=1\n");
}

// The UVM factory shape (uvm_registry.svh's `local static bit m__initialized =
// __deferred_init()`): the property is `local` and read by NOBODY; its
// initializer must still run. Distinct from the case above in that visibility
// must not gate the initialization.
TEST_CASE("class static property: local static with no reader still initializes") {
    constexpr std::string_view src = R"(
        package p;
            int registered = 0;
            function bit reg_it(); registered++; return 1; endfunction
            class C; local static bit done = reg_it(); endclass
        endpackage
        module top; import p::*; initial $display("registered=%0d", registered); endmodule
    )";
    CHECK(run_capture(src) == "registered=1\n");
}

// The eager pass's known consequence, removed: a package/$unit class forced to
// lower BEFORE any top (here by its own static initializer) used to build its
// vtable-forced method bodies at the end of lower_globals, where a virtual
// interface member wait found an EMPTY instance registry -- each top's Collect
// pass fills it -- and warned virtual-interface-never-bound even though the top
// elaborates the interface. Those bodies now drain at the first top's phase
// boundary instead, so the wait binds the instance and wakes.
TEST_CASE("class static property: eager class with a vif wait in a task still binds the interface") {
    constexpr std::string_view src = R"(
        interface bus_if; logic clk; endinterface
        class watcher;
            static watcher singleton = new;
            virtual bus_if vif;
            task run(); @(posedge vif.clk); $display("edge at %0t", $time); endtask
        endclass
        module top;
            bus_if b();
            watcher w;
            initial begin
                b.clk = 0;
                w = new;
                w.vif = b;
                fork w.run(); join_none
                #5 b.clk = 1;
                #1;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "edge at 5\n");
}

// The decisive UVM shape, measured against Verilator (count=2): each
// specialization of a parameterized class has its own statics (LRM 8.25), a
// specialization named ONLY in a typedef is still a specialization, and neither
// is ever instantiated or read. This is exactly `uvm_component_utils(T)`:
// `typedef uvm_component_registry#(T,"T") type_id` registers T by being named.
TEST_CASE("class static property: typedef-only specializations each initialize") {
    constexpr std::string_view src = R"(
        package p;
            int log[$];
            function bit reg_it(); log.push_back(1); return 1; endfunction
            class R #(type T=int); local static bit done = reg_it(); endclass
            class Foo; typedef R#(Foo) type_id; endclass
            class Bar; typedef R#(Bar) type_id; endclass
        endpackage
        module top; import p::*; initial begin Foo f = new; $display("count=%0d", log.size()); end endmodule
    )";
    CHECK(run_capture(src) == "count=2\n");
}

// Exactly once: the eager pass declares the property first, and every later
// access is a sigmap cache hit, so the initializer is queued a single time no
// matter how many reads follow. A double-queue would print n=2.
TEST_CASE("class static property: initializer runs once under multiple reads") {
    constexpr std::string_view src = R"(
        package p;
            int log[$];
            function int bump(); log.push_back(0); return log.size(); endfunction
            class C; static int x = bump(); endclass
        endpackage
        module top;
            import p::*;
            initial $display("x=%0d x=%0d n=%0d", C::x, C::x, log.size());
        endmodule
    )";
    CHECK(run_capture(src) == "x=1 x=1 n=1\n");
}

// Two specializations, each with its own static STORAGE, not just its own
// initialization: the stamps differ per specialization, so a shared slot would
// print the same value twice, and a double initialization n=3 or 4.
TEST_CASE("parameterized class: each specialization's static initializes into its own slot") {
    constexpr std::string_view src = R"(
        package p;
            int log[$];
            function int stamp(int k); log.push_back(k); return k * 100; endfunction
            class R #(int K=0); static int v = stamp(K); endclass
            class U1; typedef R#(1) t; endclass
            class U2; typedef R#(2) t; endclass
        endpackage
        module top;
            import p::*;
            initial $display("v1=%0d v2=%0d n=%0d", R#(1)::v, R#(2)::v, log.size());
        endmodule
    )";
    CHECK(run_capture(src) == "v1=100 v2=200 n=2\n");
}

// LRM 8.9's own example is `static integer fileID = $fopen("data","r")`: a
// side-effecting SYSTEM call in the initializer, run once at time zero. The
// wrapper counts the executions; the fd is nonzero because the null device opens.
TEST_CASE("class static property: the LRM 8.9 $fopen shape runs once") {
#if defined(_WIN32)
    constexpr std::string_view null_device = "NUL";
#else
    constexpr std::string_view null_device = "/dev/null";
#endif
    const std::string src = std::string(R"(
        package p;
            int n_opens = 0;
            function int open_it(); n_opens++; return $fopen(")") +
                            std::string(null_device) + R"(", "r"); endfunction
            class Packet; static int fileID = open_it(); endclass
        endpackage
        module top;
            import p::*;
            initial $display("opens=%0d ok=%0d ok=%0d", n_opens, Packet::fileID != 0, Packet::fileID != 0);
        endmodule
    )";
    CHECK(run_capture(src) == "opens=1 ok=1 ok=1\n");
}

// Within one class, initializers run in declaration order. Across classes the
// LRM defines no order; clotho runs classes in declaration order (specializations
// of one generic sorted by rendered name), recorded as implementation-defined in
// docs/TODO.md.
TEST_CASE("class static property: initializers run in declaration order") {
    constexpr std::string_view src = R"(
        package p;
            int order[$];
            function bit note(int k); order.push_back(k); return 1; endfunction
            class C;
                static bit first  = note(1);
                static bit second = note(2);
                static bit third  = note(3);
            endclass
        endpackage
        module top;
            import p::*;
            initial $display("%0d %0d %0d n=%0d", order[0], order[1], order[2], order.size());
        endmodule
    )";
    CHECK(run_capture(src) == "1 2 3 n=3\n");
}

// An initializer that reads ANOTHER class's static forces that property's
// declaration mid-emission (value_lvalue -> declare_static_prop appends the whole
// nested store ahead of the read), so it observes the initialized value whichever
// declaration order the classes have. The forward reference needs the typedef
// (LRM 8.6: a class must be declared before use). Verilator agrees: a=8 b=7.
TEST_CASE("class static property: initializer reading another class's static") {
    constexpr std::string_view src = R"(
        package p;
            typedef class B;
            class A; static int a = B::b + 1; endclass
            class B; static int b = 7; endclass
        endpackage
        module top;
            import p::*;
            initial $display("a=%0d b=%0d", A::a, B::b);
        endmodule
    )";
    CHECK(run_capture(src) == "a=8 b=7\n");
}

// A module-scope class initializes eagerly too, on the top's own Lowerer, where
// the module's signals are visible: the initializer reads `g` after g's own
// declaration initializer has run (class statics are queued after the module's
// variable initializers in the same PreInit process).
TEST_CASE("class static property: module-scope class initializes eagerly") {
    constexpr std::string_view src = R"(
        module m;
            int g = 5;
            int n_runs = 0;
            function int derive(); n_runs++; return g + 1; endfunction
            class C; local static int x = derive(); endclass
            initial $display("runs=%0d", n_runs);
        endmodule
    )";
    CHECK(run_capture(src) == "runs=1\n");
}

// Zero cost: a class with NO initialized static contributes nothing to PreInit.
// The design below has no variable initializer and no static-property
// initializer anywhere, so no PreInit process may exist at all (the way "lower: event control and `wait` on a class property"
// proved a class nothing waits on stays byte-identical).
TEST_CASE("class static property: a class with no initialized statics emits no preinit work") {
    const LowerResult r = lower_text(R"(
        module m;
            class C;
                static int x;
                int y;
                function int get(); return x; endfunction
            endclass
            initial begin C c; c = new(); $display("%0d", c.get()); end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    for (const ir::Process& p : r.module->processes()) {
        CHECK(p.activation != ir::Activation::PreInit);
    }
}

// A STATIC method may be called through an object handle as well as through the
// class scope (LRM 8.9 shows the same freedom for a static property, reading
// `p.fileID` through a handle that was never assigned; LRM 8.10 gives a static
// method no `this`). The two spellings must agree, because the callee has no
// receiver formal either way.
//
// Regression: `p.f(x)` used to splice the receiver handle as argument 0, shifting
// every actual one formal to the left. With a `ref` formal the backend then asked
// a VALUE operand for its lvalue and dereferenced a disengaged optional -- a
// SIGSEGV with no diagnostic (found compiling uvm_component::apply_config_settings,
// whose `rp.sort_by_precedence(rq)` calls `static function void (ref rsrc_q_t)`).
// The other shapes reached LLVM's own "Incorrect number of arguments passed to
// called function!" with no source location.
TEST_CASE("class static method: called through an object handle") {
    constexpr std::string_view src = R"(
        module m;
            class Pool;
                static function void bump(ref int q); q = q + 7; endfunction
                static function void show(int a); $display("show %0d", a); endfunction
                static function int answer(); return 42; endfunction
                static task announce(int a); $display("announce %0d", a); endtask
            endclass
            initial begin
                Pool p = new();
                int  x = 1;
                int  y = 1;
                p.bump(x);        // through a handle
                Pool::bump(y);    // through the class scope: the control
                p.show(3);
                Pool::show(3);
                $display("%0d %0d %0d %0d", x, y, p.answer(), Pool::answer());
                p.announce(5);
                Pool::announce(5);
            end
        endmodule
    )";
    // Both spellings reach the same body: x and y both 1+7.
    CHECK(run_capture(src) == "show 3\nshow 3\n8 8 42 42\nannounce 5\nannounce 5\n");
}

// The receiver of a static call is an ordinary expression, so it is evaluated for
// its side effects even though the handle it produces is discarded -- the same way
// the static-PROPERTY path evaluates its prefix. `made` counts the evaluations, so
// a dropped receiver would print 1 instead of 2.
TEST_CASE("class static method: receiver expression is still evaluated") {
    constexpr std::string_view src = R"(
        module m;
            class Pool;
                static int made = 0;
                static function int answer(); return 42; endfunction
            endclass
            class Maker;
                static function Pool make(); Pool::made = Pool::made + 1; return new(); endfunction
            endclass
            initial begin
                $display("%0d", Maker::make().answer());
                $display("%0d", Maker::make().made);
                $display("made=%0d", Pool::made);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "42\n2\nmade=2\n");
}

// A static method dereferences no object, so calling one through a NULL handle is
// legal and must not fatal -- exactly why LRM 8.9's `Packet p; c = $fgetc(p.fileID);`
// example needs no `new`. This is the shape that made the old receiver splice
// unsafe as well as wrong: the discarded handle was a null one.
TEST_CASE("class static method: null handle receiver does not fatal") {
    constexpr std::string_view src = R"(
        module m;
            class Pool;
                static int limit = 9;
                static function int answer(); return 42; endfunction
            endclass
            initial begin
                Pool p;
                int  x = 0;
                $display("%0d %0d %0d", p.answer(), p.limit, x);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "42 9 0\n");
}

// The UVM shape that found the fault, reduced: a static method taking a `ref` to a
// class handle, called through a handle from inside another class's method, with
// the actual reloaded from an associative array each iteration.
TEST_CASE("class static method: ref-to-handle formal through a handle in a loop") {
    constexpr std::string_view src = R"(
        module m;
            class Queue;
                int items[$];
                function void add(int v); items.push_back(v); endfunction
                function int total();
                    int s = 0;
                    foreach (items[k]) s = s + items[k];
                    return s;
                endfunction
            endclass
            class Pool;
                static function void widen(ref Queue q); q.add(q.total() + 1); endfunction
            endclass
            class Component;
                function int apply();
                    Queue  all[string];
                    string order[$];
                    Queue  rq;
                    Pool   rp = new();
                    int    sum = 0;
                    order.push_back("a");
                    order.push_back("b");
                    all["a"] = new();
                    all["b"] = new();
                    all["a"].add(10);
                    all["b"].add(20);
                    foreach (order[iter]) begin
                        rq = all[order[iter]];
                        rp.widen(rq);
                        sum = sum + rq.total();
                    end
                    return sum;
                endfunction
            endclass
            initial begin
                Component c = new();
                $display("%0d", c.apply());
            end
        endmodule
    )";
    // "a": 10 then widen appends 11 -> total 21. "b": 20 then 21 -> total 41. Sum 62.
    CHECK(run_capture(src) == "62\n");
}

// -- Virtual methods / dynamic dispatch (LRM 8.20), Phase 3 --
// A virtual method called through a base handle dispatches on the object's
// concrete type, not the handle's static type. An override reuses its base
// method's vtable slot; a non-overriding derived class inherits the base body.
// A non-virtual method (describe) that internally calls a virtual one dispatches
// dynamically too. `super.method()` binds STATICALLY to the base version.
// iverilog cannot resolve these.
TEST_CASE("class virtual dispatch: override, inherit, internal call, super") {
    constexpr std::string_view src = R"(
        module m;
            class Animal;
                virtual function int legs(); return 0; endfunction
                function int describe(); return legs() + 1; endfunction
                virtual function int noise(); return 1; endfunction
            endclass
            class Dog extends Animal;
                virtual function int legs(); return 4; endfunction
                virtual function int noise(); return 10 + super.noise(); endfunction
            endclass
            class Cat extends Animal;
                function int legs(); return 40; endfunction
            endclass
            initial begin
                Animal a;
                Dog    d = new();
                Cat    c = new();
                a = d;
                $display("%0d %0d %0d", a.legs(), a.describe(), a.noise());
                a = c;
                $display("%0d %0d %0d", a.legs(), a.describe(), a.noise());
                a = new();
                $display("%0d", a.legs());
            end
        endmodule
    )";
    // Dog: legs 4, describe legs()+1=5, noise 10+super(1)=11
    // Cat: legs 40, describe 41, noise inherited Animal 1
    // Animal: legs 0
    CHECK(run_capture(src) == "4 5 11\n40 41 1\n0\n");
}

// A newly-introduced virtual method in a derived class (appended vtable slot),
// dispatched through the derived-static handle, alongside an inherited slot.
TEST_CASE("class virtual dispatch: derived-introduced virtual, multi-slot") {
    constexpr std::string_view src = R"(
        module m;
            class Base;
                virtual function int a(); return 1; endfunction
            endclass
            class Mid extends Base;
                virtual function int a(); return 2; endfunction
                virtual function int b(); return 20; endfunction
            endclass
            initial begin
                Base bh;
                Mid  m = new();
                bh = m;
                $display("%0d %0d", bh.a(), m.b());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 20\n");
}

// A virtual method returning a non-scalar (string / unpacked struct / container)
// dispatches like any virtual call; the call-temp scanners (build_str_temps,
// build_dynarr_temps, agg-return) recognize CallVirtual.
TEST_CASE("class virtual dispatch: string return") {
    constexpr std::string_view src = R"(
        module m;
            class Base;    virtual function string name(); return "base";    endfunction endclass
            class Derived extends Base;
                virtual function string name(); return "derived"; endfunction
            endclass
            initial begin
                Base b;
                Derived d = new();
                b = new(); $display("%s", b.name());
                b = d;     $display("%s", b.name());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "base\nderived\n");
}

TEST_CASE("class virtual dispatch: unpacked struct return") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int x; int y; } pt;
            class Base;
                virtual function pt origin(); pt p; p.x = 0; p.y = 0; return p; endfunction
            endclass
            class Shifted extends Base;
                virtual function pt origin(); pt p; p.x = 10; p.y = 20; return p; endfunction
            endclass
            initial begin
                Base    b;
                Shifted s = new();
                pt      r;
                b = new(); r = b.origin(); $display("%0d %0d", r.x, r.y);
                b = s;     r = b.origin(); $display("%0d %0d", r.x, r.y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 0\n10 20\n");
}

// A virtual TASK (LRM 8.20) dispatches on the concrete type through a base handle
// over the task (coroutine) ABI — including a time-consuming task (#delay) and a
// non-virtual task that calls a virtual one internally.
TEST_CASE("class virtual task: dynamic dispatch, time-consuming") {
    constexpr std::string_view src = R"(
        module m;
            class Base;
                virtual task run(); $display("base run"); endtask
                virtual task step(int n); #(n) $display("base step %0t", $time); endtask
                task go(); run(); step(5); endtask
            endclass
            class Der extends Base;
                virtual task run(); $display("der run"); endtask
                virtual task step(int n); #(n*2) $display("der step %0t", $time); endtask
            endclass
            initial begin
                Base b;
                Der  d = new();
                b = new(); b.go();
                b = d;     b.go();
            end
        endmodule
    )";
    // base go: run + #5 step (t=5). der go: dispatched run + #10 step (t=5+10=15).
    CHECK(run_capture(src) == "base run\nbase step 5\nder run\nder step 15\n");
}

// A pure virtual TASK (LRM 8.21 + 13.3) dispatches on the concrete type over the
// task (coroutine) ABI: the abstract-class slot's never-called stub carries the
// `is_task` flag, so the TaskCallVirtual signature is the one every override was
// built with. Covers an argument, a time-consuming override, and a concrete base
// task that enables the pure one internally.
TEST_CASE("pure virtual task: dynamic dispatch, time-consuming") {
    constexpr std::string_view src = R"(
        module m;
            virtual class Base;
                pure virtual task t(int x);
                task go(); t(3); $display("go %0t", $time); endtask
            endclass
            class Der extends Base;
                virtual task t(int x); #(x) $display("der t %0d %0t", x, $time); endtask
            endclass
            class Twice extends Base;
                virtual task t(int x); #(x*2) $display("twice t %0d %0t", x, $time); endtask
            endclass
            initial begin
                Base  b;
                Der   d = new();
                Twice w = new();
                b = d; b.t(4);
                b = w; b.t(4);
                b = d; b.go();
            end
        endmodule
    )";
    // Der t(4): #4 -> t=4. Twice t(4): #8 -> t=12. go: dispatched t(3), #3 -> t=15.
    CHECK(run_capture(src) == "der t 4 4\ntwice t 4 12\nder t 3 15\ngo 15\n");
}

// -- Abstract classes (`virtual class`, LRM 8.21) --
// An abstract class cannot be instantiated but is a valid handle type and base;
// its concrete virtual methods dispatch dynamically on the derived object. A
// derived class that omits an override inherits the abstract base's body.
TEST_CASE("abstract class: concrete virtual dispatch through the base") {
    constexpr std::string_view src = R"(
        module m;
            virtual class Shape;
                virtual function int area(); return 0; endfunction
                virtual function int kind(); return 0; endfunction
                function int describe(); return area() + kind(); endfunction
            endclass
            class Square extends Shape;
                int s;
                function new(int side); s = side; endfunction
                virtual function int area(); return s * s; endfunction
                virtual function int kind(); return 1; endfunction
            endclass
            class Circle extends Shape;
                int r;
                function new(int rad); r = rad; endfunction
                virtual function int area(); return 3 * r * r; endfunction
            endclass
            initial begin
                Shape  sh;
                Square sq = new(5);
                Circle ci = new(2);
                sh = sq; $display("%0d %0d %0d", sh.area(), sh.kind(), sh.describe());
                sh = ci; $display("%0d %0d %0d", sh.area(), sh.kind(), sh.describe());
            end
        endmodule
    )";
    // Square: area 25, kind 1, describe 26. Circle: area 12, kind inherited 0, describe 12.
    CHECK(run_capture(src) == "25 1 26\n12 0 12\n");
}

// A pure virtual method (LRM 8.21) — a MethodPrototypeSymbol with no body, whose
// concrete overrides slang does not link via getOverride() — dispatches on the
// object's concrete type through an abstract base handle, both with and without
// arguments, and via a non-virtual method that calls it internally. The
// name-keyed vtable slot and a prototype-built signature stub (never executed)
// make this work.
TEST_CASE("pure virtual: dispatch through the abstract base, no args") {
    constexpr std::string_view src = R"(
        module m;
            virtual class Shape;
                pure virtual function int area();
                virtual function int kind(); return 0; endfunction
                function int describe(); return area() + kind(); endfunction
            endclass
            class Square extends Shape;
                int s;
                function new(int side); s = side; endfunction
                virtual function int area(); return s * s; endfunction
                virtual function int kind(); return 1; endfunction
            endclass
            class Circle extends Shape;
                int r;
                function new(int rad); r = rad; endfunction
                virtual function int area(); return 3 * r * r; endfunction
            endclass
            initial begin
                Shape  sh;
                Square sq = new(5);
                Circle ci = new(2);
                sh = sq; $display("%0d %0d %0d", sh.area(), sh.kind(), sh.describe());
                sh = ci; $display("%0d %0d %0d", sh.area(), sh.kind(), sh.describe());
            end
        endmodule
    )";
    // Square: area 25, kind 1, describe 26. Circle: area 12, kind inherited 0, describe 12.
    CHECK(run_capture(src) == "25 1 26\n12 0 12\n");
}

TEST_CASE("pure virtual: dispatch with arguments") {
    constexpr std::string_view src = R"(
        module m;
            virtual class Op;
                pure virtual function int apply(int a, int b);
                function int twice(int x); return apply(x, x); endfunction
            endclass
            class Add extends Op; virtual function int apply(int a, int b); return a + b; endfunction endclass
            class Mul extends Op; virtual function int apply(int a, int b); return a * b; endfunction endclass
            initial begin
                Op  o;
                Add a = new();
                Mul mm = new();
                o = a;  $display("%0d %0d", o.apply(3, 4), o.twice(5));
                o = mm; $display("%0d %0d", o.apply(3, 4), o.twice(5));
            end
        endmodule
    )";
    // Add: 3+4=7, twice(5)=5+5=10. Mul: 3*4=12, twice(5)=5*5=25.
    CHECK(run_capture(src) == "7 10\n12 25\n");
}

// A pure virtual carried through two abstract levels, overridden in the concrete
// leaf WITHOUT the `virtual` keyword (an implicit override slang does not link) —
// the name-keyed slot still matches it.
TEST_CASE("pure virtual: multi-level abstract, implicit override") {
    constexpr std::string_view src = R"(
        module m;
            virtual class A; pure virtual function int v(); endclass
            virtual class B extends A; virtual function int w(); return 100; endfunction endclass
            class C extends B; function int v(); return 7; endfunction endclass
            initial begin
                A a;
                B b;
                C c = new();
                a = c; $display("%0d", a.v());
                b = c; $display("%0d %0d", b.v(), b.w());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7\n7 100\n");
}

// A pure virtual returning a non-scalar: the never-called stub reuses
// build_function's return shape, so its signature is the one the override was built
// with. A string handle returns as a loaded value (and feeds a concrete base method
// that concatenates it); an unpacked struct returns through the trailing out-param
// the caller owns.
TEST_CASE("pure virtual: string return") {
    constexpr std::string_view src = R"(
        module m;
            virtual class Named;
                pure virtual function string name();
                function string shout(); return {name(), "!"}; endfunction
            endclass
            class Dog extends Named; virtual function string name(); return "dog"; endfunction endclass
            class Cat extends Named; function string name(); return "cat"; endfunction endclass
            initial begin
                Named n;
                Dog   d = new();
                Cat   c = new();
                n = d; $display("%s %s", n.name(), n.shout());
                n = c; $display("%s %s", n.name(), n.shout());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "dog dog!\ncat cat!\n");
}

TEST_CASE("pure virtual: unpacked struct return") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int x; int y; } pt;
            virtual class Maker;
                pure virtual function pt make();
            endclass
            class Origin extends Maker;
                virtual function pt make(); pt p; p.x = 0; p.y = 0; return p; endfunction
            endclass
            class Shifted extends Maker;
                virtual function pt make(); pt p; p.x = 10; p.y = 20; return p; endfunction
            endclass
            initial begin
                Maker   mk;
                Origin  o = new();
                Shifted s = new();
                pt      r;
                mk = o; r = mk.make(); $display("%0d %0d", r.x, r.y);
                mk = s; r = mk.make(); $display("%0d %0d", r.x, r.y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 0\n10 20\n");
}

// A container result (queue / dynamic array / assoc) takes the third return shape:
// the stub Rets its frame handle lvalue, like build_function, so the backend
// deep-copies it out through the trailing out-param. Dispatched directly and from a
// concrete base method that consumes the pure result.
TEST_CASE("pure virtual: queue return") {
    constexpr std::string_view src = R"(
        module m;
            typedef int q_t[$];
            virtual class Src;
                pure virtual function q_t items();
                function int total(); q_t v; int s; s = 0; v = items(); foreach (v[i]) s += v[i]; return s; endfunction
            endclass
            class Two extends Src;
                virtual function q_t items(); q_t r; r.push_back(1); r.push_back(2); return r; endfunction
            endclass
            class Three extends Src;
                virtual function q_t items(); q_t r; r.push_back(7); r.push_back(8); r.push_back(9); return r; endfunction
            endclass
            initial begin
                Src   s;
                Two   a = new();
                Three b = new();
                q_t   v;
                s = a; v = s.items(); $display("%0d %0d %0d", v.size(), v[1], s.total());
                s = b; v = s.items(); $display("%0d %0d %0d", v.size(), v[2], s.total());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 2 3\n3 9 24\n");
}

// An aggregate that owns heap (a string member) now returns by value like any
// other: the return ABI's copy is per-leaf (emit_agg_deep_copy) instead of a
// memcpy, so the caller's result temp owns its own strings. Through a virtual
// dispatch, so the pure stub's signature and the override's agree.
TEST_CASE("pure virtual: aggregate return with a string member") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { string s; int i; } rec;
            virtual class Base;
                pure virtual function rec f();
            endclass
            class Der extends Base;
                string tag;
                function new(string t); tag = t; endfunction
                virtual function rec f();
                    rec r;
                    r.s = {"<", tag, ">"};
                    r.i = tag.len();
                    return r;
                endfunction
            endclass
            Base b;
            rec  got;
            initial begin
                b   = Der::new("first");
                got = b.f();
                $display("[%s] %0d", got.s, got.i);
                b   = Der::new("0123456789012345678901234567890123456789");
                got = b.f();
                $display("[%s] %0d", got.s, got.i);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "[<first>] 5\n[<0123456789012345678901234567890123456789>] 40\n");
}

// -- Parameterized classes (LRM 8.25) --
// slang monomorphizes each `C#(args)` into a distinct, fully-substituted
// ClassType, so each specialization lowers as an independent nominal class. Type
// and value parameters, param-sized members, and methods over the type parameter
// all fall out.
TEST_CASE("parameterized class: type + value params, param-sized array") {
    constexpr std::string_view src = R"(
        module m;
            class Vec #(type T = int, int N = 4);
                T   data[N];
                function void set(int i, T v); data[i] = v; endfunction
                function T    get(int i);       return data[i]; endfunction
                function int  size();           return N; endfunction
            endclass
            initial begin
                Vec#(int, 3)  vi = new();
                Vec#(byte, 2) vb = new();
                vi.set(0, 100); vi.set(1, 200);
                vb.set(0, 8'sd5);
                $display("%0d %0d %0d", vi.get(0), vi.get(1), vi.size());
                $display("%0d %0d", vb.get(0), vb.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "100 200 3\n5 2\n");
}

// A derived class extending a specific specialization (`extends base#(5)`); the
// value parameter flows into a member initializer.
TEST_CASE("parameterized class: inheritance from a specialization") {
    constexpr std::string_view src = R"(
        module m;
            class base_cls #(int b = 20); int a = b; endclass
            class ext_cls #(int e = 25) extends base_cls #(5); int c = e; endclass
            initial begin
                ext_cls #(15) inst = new();
                $display("%0d %0d", inst.a, inst.c);
            end
        endmodule
    )";
    // base#(5) -> a=5; ext#(15) -> c=15.
    CHECK(run_capture(src) == "5 15\n");
}

// Each specialization has its own static storage (LRM 8.25): distinct
// ClassPropertySymbols -> distinct signals. Read via `C#(N)::s`.
TEST_CASE("parameterized class: per-specialization static members") {
    constexpr std::string_view src = R"(
        module m;
            class Counter #(int ID = 0);
                static int count = 0;
                function new(); count++; endfunction
            endclass
            initial begin
                Counter#(1) a = new();
                Counter#(1) b = new();
                Counter#(2) c = new();
                $display("%0d %0d", Counter#(1)::count, Counter#(2)::count);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 1\n");
}

// A value parameter read through an instance (`obj.param`, LRM 8.5) and via scope
// resolution (`C#(N)::param`) — both fold to the specialization's constant.
TEST_CASE("parameterized class: value parameter access") {
    constexpr std::string_view src = R"(
        module m;
            class C #(int W = 8); int x = W; endclass
            initial begin
                C#(34) o = new();
                $display("%0d %0d", o.W, C#(16)::W);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "34 16\n");
}

// UVM's `uvm_resource#(T)` shape (uvm_resource.svh:57): a self-referential
// singleton static (`static this_type my_type = get_type();`, where
// `get_type()` reads `my_type`, null on first call, and assigns it) inside a
// generic class, instantiated with every non-integral T a real testbench
// throws at `uvm_config_db#(T)` / `uvm_resource_db#(T)`. A prior investigation
// (docs/TODO.md, "Class static member initializer calling a virtual/static
// factory method...") misattributed a real-design failure to this shape being
// broken for SOME non-integral T; it root-caused instead to an unrelated,
// already-tracked gap (covergroups, not implemented at all -- see the
// covergroup test below). This pins that the shape itself is sound for every
// non-integral T that has an IR representation: a class handle, a virtual
// interface, a queue, and an associative array (dynamic array and string are
// exercised elsewhere; T=int is the class's own default and covered by every
// other parameterized-class test above).
TEST_CASE("parameterized class: self-referential singleton static over class/vif/queue/assoc T") {
    constexpr std::string_view src = R"(
        interface IF; logic clk; endinterface
        class Payload; int v; endclass
        class C #(type T = int);
            typedef C#(T) this_type;
            static this_type my_type = get_type();
            T val;
            static function this_type get_type();
                if (my_type == null) my_type = new();
                return my_type;
            endfunction
        endclass
        module m;
            IF ifc();
            initial begin
                C#(Payload)          cc;
                C#(virtual IF)       cv;
                typedef int intq_t[$];
                typedef int assoc_t[string];
                C#(intq_t)           cq;
                C#(assoc_t)          ca;
                cc = C#(Payload)::get_type();
                cv = C#(virtual IF)::get_type();
                cq = C#(intq_t)::get_type();
                ca = C#(assoc_t)::get_type();
                // Idempotent: a second get_type() through the same
                // specialization returns the SAME singleton, never a new one.
                $display("%b %b %b %b", cc == C#(Payload)::get_type(),
                          cv == C#(virtual IF)::get_type(),
                          cq == C#(intq_t)::get_type(),
                          ca == C#(assoc_t)::get_type());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 1 1\n");
}

// The shape the misattribution above named: a class embedding a covergroup,
// reached through `lower_type` as a class property's type -- the way a UVM
// register model class embeds one and gets pulled through a generic-class type
// parameter under eager static init (LRM 6.21). This used to be the design's
// most common route into the "unsupported non-integral type" refusal, which
// named neither covergroups nor the class that actually held one.
//
// Functional coverage now lowers (docs/design/functional-coverage.md): a
// covergroup type is a nullable 64-bit handle, so an embedded one is an ordinary
// integral property and a class holding it lays out like any other. A covergroup
// the constructor never builds stays null and samples nothing, which is exactly
// what LRM 19.4 says of one left unconstructed -- so this compiles and runs.
TEST_CASE("a class may embed a covergroup (LRM 19.4)") {
    // `covergroup cg; endgroup` inside a class implicitly declares `cg` as BOTH
    // the embedded covergroup type and a property of that type (LRM 19.3 --
    // `cg = new()` in the constructor addresses it directly, no separate property
    // declaration).
    CHECK(run_capture(R"(
        module m;
            class C;
                bit [1:0] v;
                covergroup cg;
                    cp: coverpoint v;
                endgroup
                function new(); cg = new(); endfunction
            endclass
            initial begin
                C o = new();
                o.v = 2;
                o.cg.sample();
                $write("%0f\n", o.cg.get_inst_coverage());
                $finish;
            end
        endmodule
    )") == "25.000000\n");
}

// -- Forward typedef classes (`typedef class C;`, LRM 6.18 / 8.27) --
// Class resolution itself needed no work: lower_class_type's intern-first
// cache keys on the ClassType symbol pointer, which slang resolves a forward
// declaration and its later full definition to identically, so mutual
// cross-class handle references fall out for free. lower_members did need a
// fix -- it loud-failed on the ForwardingTypedef symbol (the declaration
// itself) wherever it appears outside the top compilation-unit scope; see
// docs/TODO.md.

// Two classes forward-referencing each other's handle type: A's field type B
// is declared before B exists, and B's method takes an A argument before A's
// body (only its header) is complete.
TEST_CASE("forward typedef: two classes with mutual handle references") {
    constexpr std::string_view src = R"(
        module m;
            typedef class B;
            class A;
                B b;
                int x;
                function new(); x = 1; endfunction
                function void link(B other); b = other; endfunction
                function int read_b(); return b.y; endfunction
            endclass
            class B;
                A a;
                int y;
                function new(int yy); y = yy; endfunction
            endclass
            initial begin
                A obj; B bobj;
                obj = new(); bobj = new(42);
                obj.link(bobj);
                $display("%0d %0d %b", obj.x, obj.read_b(), obj.b == null);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 42 0\n");
}

// A three-way forward-reference cycle (A -> B -> C -> A), each needing only
// the others' names, not their bodies, at declaration time.
TEST_CASE("forward typedef: three-way mutual reference cycle") {
    constexpr std::string_view src = R"(
        module m;
            typedef class B;
            typedef class C;
            class A; B b; int x; function new(); x = 1; endfunction endclass
            class B; C c; int y; function new(); y = 2; endfunction endclass
            class C; A a; int z; function new(); z = 3; endfunction endclass
            initial begin
                A obj;
                obj = new();
                $display("%0d", obj.x);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1\n");
}

// LRM 6.18: "legal to have a forward type declaration in the same scope,
// either before or after the final type definition" -- a forward decl
// trailing its own definition is a legal no-op.
TEST_CASE("forward typedef: declaration after the definition is legal") {
    constexpr std::string_view src = R"(
        module m;
            class D; int w; function new(); w = 7; endfunction endclass
            typedef class D;
            initial begin
                D d;
                d = new();
                $display("%0d", d.w);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7\n");
}

// LRM 6.18: "legal to have multiple forward type declarations for the same
// type identifier in the same scope".
TEST_CASE("forward typedef: duplicate forward declarations are legal") {
    constexpr std::string_view src = R"(
        module m;
            typedef class E;
            typedef class E;
            class E; int v; function new(); v = 9; endfunction endclass
            initial begin
                E e;
                e = new();
                $display("%0d", e.v);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "9\n");
}

// LRM 6.18: "It shall be an error if the type_identifier does not resolve to
// a data type" -- a forward decl with no matching definition anywhere in
// scope is rejected (by slang, at bind time).
TEST_CASE("forward typedef: an unresolved forward declaration is an error") {
    const std::string d = fails(R"(
        module m;
            typedef class F;
            initial $display("unreachable");
        endmodule
    )");
    CHECK(d.find("forward typedef") != std::string::npos);
}

// LRM 8.4: "Accessing non-static members ... via a null object handle is
// illegal. The result of an illegal access via a null object handle is
// indeterminate, and implementations may issue an error." A class handle is raw
// pointer bits, so the untrapped outcome is a load from address zero and a
// segfault naming nothing; clotho guards every dereference instead and ends the
// run with a located fatal. Out of process because the fatal exits.
TEST_CASE("null handle dereference is a located fatal, not a segfault") {
    constexpr std::string_view src = "module m;\n"
                                     "    class Packet;\n"
                                     "        int id;\n"
                                     "    endclass\n"
                                     "    Packet p;\n"
                                     "    initial begin\n"
                                     "        $display(\"before\");\n"
                                     "        p.id = 1;\n"
                                     "        $display(\"after\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    // The store never happens, and nothing after it runs.
    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: dereference of a null class handle") != std::string::npos);
    // The caret lands on the handle expression, not on the whole `p.id` member
    // access: the report has to name what was null.
    CHECK(run.err.find("source:8:9") != std::string::npos);
    CHECK(run.err.find("8 |         p.id = 1;\n") != std::string::npos);
    CHECK(run.err.find("  |         ^\n") != std::string::npos);
}

// A method called on a null handle passes null as `this`, so the guard fires at
// the first property the body touches -- inside the callee, where the source
// spells no handle at all. The report then points at the property reference.
TEST_CASE("a method reached through a null handle traps at its property access") {
    constexpr std::string_view src = "module m;\n"
                                     "    class Counter;\n"
                                     "        int n;\n"
                                     "        function void bump();\n"
                                     "            n = n + 1;\n"
                                     "        endfunction\n"
                                     "    endclass\n"
                                     "    Counter c;\n"
                                     "    initial begin\n"
                                     "        c = null;\n"
                                     "        c.bump();\n"
                                     "        $display(\"after\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.empty());
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: dereference of a null class handle") != std::string::npos);
    CHECK(run.err.find("5 |             n = n + 1;\n") != std::string::npos);
}

// The guard is a null test, not a "was it ever new'd" test: an explicit
// `h = null` after a live object is just as fatal, and a handle that holds an
// object stays untouched by the check.
TEST_CASE("a handle nulled after use is fatal; a live one is not") {
    constexpr std::string_view live = R"(
        module m;
            class C; int v; endclass
            initial begin
                C a, b;
                a = new();
                a.v = 4;
                b = a;
                b.v = b.v + 1;
                $display("%0d", a.v);
            end
        endmodule
    )";
    CHECK(run_capture(live) == "5\n");

    constexpr std::string_view nulled = "module m;\n"
                                        "    class C;\n"
                                        "        int v;\n"
                                        "    endclass\n"
                                        "    initial begin\n"
                                        "        C a;\n"
                                        "        a = new();\n"
                                        "        a.v = 4;\n"
                                        "        $display(\"%0d\", a.v);\n"
                                        "        a = null;\n"
                                        "        a.v = 5;\n"
                                        "    end\n"
                                        "endmodule\n";

    const test::DesignRun run = test::run_design_captured(nulled);
    CHECK(run.out == "4\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("11 |         a.v = 5;\n") != std::string::npos);
}

// LRM 8.4 puts a virtual method reached through a null handle in the same class
// of illegal accesses as a property. The vtable load is the first thing that
// would fault, so the receiver takes the guard before it — and the caret lands
// on the call site, which is where the design named the null handle.
TEST_CASE("virtual dispatch through a null handle is a located fatal") {
    constexpr std::string_view src = "module m;\n"
                                     "    class Base;\n"
                                     "        virtual function int tag();\n"
                                     "            return 1;\n"
                                     "        endfunction\n"
                                     "    endclass\n"
                                     "    Base b;\n"
                                     "    initial begin\n"
                                     "        $display(\"before\");\n"
                                     "        $display(\"%0d\", b.tag());\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: dereference of a null class handle") != std::string::npos);
    CHECK(run.err.find("10 |         $display(\"%0d\", b.tag());\n") != std::string::npos);
}

// -- shallow copy, `dst = new src` (LRM 8.12) ---------------------------------

// LRM 8.12's own worked example, values included: `b2.i = 10` changes only the
// copy, `b2.a.j = 50` changes the object BOTH handles point at ("objects, however,
// are not copied, only their handles"). iverilog 13 rejects the nested member
// path `b1.a.j`.
TEST_CASE("class shallow copy: values are independent, handles are shared") {
    constexpr std::string_view src = R"(
        module m;
            class baseA; integer j = 5; endclass
            class B;
                integer i = 1;
                baseA a = new;
            endclass
            initial begin
                B b1, b2;
                b1 = new;
                b2 = new b1;
                b2.i = 10;
                b2.a.j = 50;
                $display("%0d %0d %0d %b", b1.i, b1.a.j, b2.i, b1.a == b2.a);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 50 10 1\n");
}

// LRM 8.12 step 1: the allocation "shall not call the object's constructor or
// execute any variable declaration initialization assignments". So the source's
// current value survives into the copy instead of being reset to the initializer,
// and the constructor runs once for the whole test.
TEST_CASE("class shallow copy: no constructor, no declaration initializers") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                int i = 1;
                function new(); $display("ctor"); endfunction
            endclass
            initial begin
                C c1, c2;
                c1 = new;
                c1.i = 99;
                c2 = new c1;
                $display("%0d", c2.i);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "ctor\n99\n");
}

// A property that is a value type owning a heap buffer copies by VALUE (LRM 8.12
// "all of the variables are copied"), so writing through the copy cannot reach the
// source's buffer. Covers all four: string, queue, dynamic array, associative
// array.
TEST_CASE("class shallow copy: string, queue, dynamic and associative members copy by value") {
    constexpr std::string_view src = R"(
        module m;
            class Bag;
                string s;
                int    q[$];
                int    d[];
                int    a[string];
            endclass
            initial begin
                Bag g1, g2;
                g1 = new;
                g1.s = "abc";
                g1.q.push_back(7);
                g1.d = new[2];
                g1.d[0] = 3;
                g1.a["k"] = 4;
                g2 = new g1;
                g2.s = "xyz";
                g2.q.push_back(8);
                g2.d[0] = 30;
                g2.a["k"] = 40;
                $display("%s %0d %0d %0d", g1.s, g1.q.size(), g1.d[0], g1.a["k"]);
                $display("%s %0d %0d %0d", g2.s, g2.q.size(), g2.d[0], g2.a["k"]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "abc 1 3 4\nxyz 2 30 40\n");
}

// The object allocated is of the SOURCE's class, not of the expression's static
// type: copying a Derived through a Base-typed handle must yield a Derived, which
// is observable through a virtual call on the copy. Clotho dispatches the copy
// itself through the source's vtable to that class's synthesized copy thunk
// (compute_vtable's kCopySlot), which is what makes the allocation the right size.
// iverilog 13 ASSERTS on this case (vvp_cobject.cc:83 `defn_ == that->defn_`).
TEST_CASE("class shallow copy: through a base handle copies the derived object") {
    constexpr std::string_view src = R"(
        module m;
            class Base;
                int bi = 1;
                virtual function string who(); return "Base"; endfunction
            endclass
            class Derived extends Base;
                int di = 2;
                virtual function string who(); return "Derived"; endfunction
            endclass
            initial begin
                Base    pb, pc;
                Derived d1;
                d1 = new;
                d1.bi = 11;
                d1.di = 22;
                pb = d1;
                pc = new pb;
                $display("%s %0d", pc.who(), pc.bi);
                pc.bi = 111;
                $display("%0d %0d", d1.bi, pc.bi);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "Derived 11\n11 111\n");
}

// The static type may be an abstract class (LRM 8.21): nothing instantiates it, the
// dispatch still lands on the concrete class two levels down, and inherited
// properties come across.
TEST_CASE("class shallow copy: through an abstract handle reaches the concrete class") {
    constexpr std::string_view src = R"(
        module m;
            virtual class Abs;
                int ai = 1;
                pure virtual function int tag();
            endclass
            class Mid extends Abs;
                int mi = 2;
                virtual function int tag(); return 20; endfunction
            endclass
            class Leaf extends Mid;
                virtual function int tag(); return 30; endfunction
            endclass
            initial begin
                Abs  ah, ac;
                Leaf lf;
                lf = new;
                lf.ai = 11;
                lf.mi = 12;
                ah = lf;
                ac = new ah;
                $display("%0d %0d", ac.tag(), ac.ai);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "30 11\n");
}

// Copying `this` from inside a method, an unpacked struct and a fixed unpacked
// array property copying element-wise, and a self-referential handle property
// staying a handle.
TEST_CASE("class shallow copy: `new this` in a method, aggregate members, self-reference") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int x; int y; } pt_t;
            class Agg;
                pt_t p;
                int  arr[3];
                Agg  peer;
                function Agg dup(); return new this; endfunction
            endclass
            initial begin
                Agg a1, a2;
                a1 = new;
                a1.p.x = 1;
                a1.p.y = 2;
                a1.arr[0] = 5;
                a1.arr[2] = 6;
                a1.peer = a1;
                a2 = a1.dup();
                a2.p.x = 100;
                a2.arr[0] = 500;
                $display("%0d %0d %0d %0d", a1.p.x, a1.p.y, a1.arr[0], a1.arr[2]);
                $display("%0d %0d %0d %b", a2.p.x, a2.p.y, a2.arr[0], a2.peer == a1);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 2 5 6\n100 2 500 1\n");
}

// The declaration-initializer spelling of the same expression (the LRM's own
// `B b2 = new b1;`), which reaches lower_expr through lower_var_decl rather than
// through an assignment. Declared `automatic` deliberately: a block-scope
// declaration in a module defaults to STATIC lifetime, whose initializer runs
// before time 0 (LRM 6.21) -- so the un-annotated spelling copies a still-null
// handle, which is a separate question from this feature. With `automatic` the
// copy happens where it is written, which is what the line below pins.
TEST_CASE("class shallow copy: as a declaration initializer") {
    constexpr std::string_view src = R"(
        module m;
            class C; int i; endclass
            initial begin
                C c1;
                c1 = new;
                c1.i = 4;
                begin
                    automatic C c2 = new c1;
                    c2.i = 5;
                    $display("%0d %0d", c1.i, c2.i);
                end
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4 5\n");
}

// `new null_handle` has no object to copy. Both lowerings reach the same guard:
// the non-polymorphic one dereferences the source to read its properties, the
// polymorphic one dereferences it to load the vtable it dispatches through. Out of
// process because the fatal exits. (iverilog 13 dies here without a diagnostic
// naming the source line.)
TEST_CASE("class shallow copy: a null source is a located fatal") {
    constexpr std::string_view plain = "module m;\n"
                                       "    class C;\n"
                                       "        int i;\n"
                                       "    endclass\n"
                                       "    initial begin\n"
                                       "        C p, q;\n"
                                       "        $display(\"before\");\n"
                                       "        q = new p;\n"
                                       "        $display(\"after\");\n"
                                       "    end\n"
                                       "endmodule\n";

    const test::DesignRun run = test::run_design_captured(plain);
    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: dereference of a null class handle") != std::string::npos);
    CHECK(run.err.find("8 |         q = new p;\n") != std::string::npos);

    constexpr std::string_view poly = "module m;\n"
                                      "    class V;\n"
                                      "        int i;\n"
                                      "        virtual function int f();\n"
                                      "            return i;\n"
                                      "        endfunction\n"
                                      "    endclass\n"
                                      "    initial begin\n"
                                      "        V p, q;\n"
                                      "        $display(\"before\");\n"
                                      "        q = new p;\n"
                                      "        $display(\"after\");\n"
                                      "    end\n"
                                      "endmodule\n";

    const test::DesignRun vrun = test::run_design_captured(poly);
    CHECK(vrun.out == "before\n");
    CHECK(test::design_exit_code(vrun) != 0);
    CHECK(vrun.err.find("fatal: dereference of a null class handle") != std::string::npos);
}

// An `extern virtual` method (LRM 8.24) declares the prototype in the class and
// the body outside it, so the body is not a member subroutine of the class and a
// vtable built only from members leaves the slot empty. Every level here is
// covered: a root abstract class whose extern body IS the slot's implementation, a
// derived class overriding one extern with another extern while inheriting the
// other, and a leaf overriding an inherited extern with an inline body. Tasks as
// well as functions, since the two take different ABIs.
TEST_CASE("virtual dispatch reaches an out-of-block `extern virtual` body") {
    constexpr std::string_view src = R"(
        module m;
            virtual class Abs;
                extern virtual function int tag();
                extern virtual task show();
                pure virtual function int pv();
            endclass
            function int Abs::tag(); return 1; endfunction
            task Abs::show(); #1 $display("abs show"); endtask

            class Mid extends Abs;
                extern virtual function int tag();
                virtual function int pv(); return 7; endfunction
            endclass
            function int Mid::tag(); return 2; endfunction

            class Leaf extends Mid;
                virtual task show(); #1 $display("leaf show"); endtask
            endclass

            initial begin
                Abs  a;
                Mid  mid = new;
                Leaf lf  = new;
                a = mid;
                $display("%0d %0d", a.tag(), a.pv());
                a.show();
                a = lf;
                $display("%0d %0d", a.tag(), a.pv());
                a.show();
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 7\nabs show\n2 7\nleaf show\n");
}

// -- Runtime type identity and `$cast` (LRM 6.24.2 / 8.16) --

// The object body carries a class-descriptor pointer at field 0 in EVERY class,
// not only a polymorphic one. It has to be uniform across a hierarchy: prefix
// layout puts the base's properties first so an upcast is the same pointer at the
// same offsets, and a base laid out without the header while its derived class
// has one shifts every inherited property by a word. Whether some derived class
// introduces a virtual method is not a property of the base being laid out, so
// the header cannot be conditioned on it. Reading `a.x` here through the base
// handle used to return the low half of the vtable pointer.
TEST_CASE("a plain base of a polymorphic class keeps its property offsets") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int x;
                function new(); x = 7; endfunction
            endclass
            class B extends A;
                virtual function int f(); return 42; endfunction
            endclass
            initial begin
                B b = new;
                A a = b;
                $display("%0d %0d %0d", b.x, a.x, b.f());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7 7 42\n");
}

// LRM 8.16 case 2, the only case that needs a run-time test: the destination
// descends from the source's static type, so the object's own class decides. A
// hit assigns and answers 1; a miss leaves the destination alone and answers 0.
TEST_CASE("$cast: down-cast succeeds on the object's own class") {
    constexpr std::string_view src = R"(
        module m;
            class A; int x; endclass
            class B extends A; int y; endclass
            class C extends A; int z; endclass
            initial begin
                A a; B b; C c; int r;
                b = new; b.x = 1; b.y = 2;
                a = b;
                r = $cast(b, a);
                $display("%0d %0d %0d", r, b.x, b.y);
                c = new; c.z = 9;
                r = $cast(c, a);
                $display("%0d %0d", r, c.z);
            end
        endmodule
    )";
    // The sibling cast fails and leaves `c` pointing at its own object.
    CHECK(run_capture(src) == "1 1 2\n0 9\n");
}

// The test is an ancestor test, not an equality test: a grandchild satisfies a
// cast to the middle class, and the exact class satisfies its own.
TEST_CASE("$cast: a down-cast accepts any descendant of the destination") {
    constexpr std::string_view src = R"(
        module m;
            class A; endclass
            class B extends A; int y; endclass
            class D extends B; int w; endclass
            initial begin
                A a; B b; D d; int r;
                d = new; d.w = 5; d.y = 3;
                a = d;
                r = $cast(b, a);
                $display("%0d %0d", r, b.y);
                r = $cast(d, a);
                $display("%0d %0d", r, d.w);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 3\n1 5\n");
}

// LRM 8.16 case 1 (the destination is the source's class or an ancestor of it)
// and case 3 (the literal `null`) cannot fail, so they lower to a plain
// assignment and a constant 1 with no run-time test at all.
TEST_CASE("$cast: an up-cast, a same-type cast and a literal null always succeed") {
    constexpr std::string_view src = R"(
        module m;
            class A; int x; endclass
            class B extends A; endclass
            initial begin
                A a; B b; B b2; int r;
                b = new; b.x = 4;
                r = $cast(a, b);
                $display("%0d %0d", r, a.x);
                r = $cast(b2, b);
                $display("%0d %0d", r, b2.x);
                r = $cast(b2, null);
                $display("%0d %0d", r, b2 == null);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 4\n1 4\n1 1\n");
}

// A source that is null at run time, in a cast-compatible pair, succeeds and
// assigns null. LRM 8.16 is ambiguous here -- case 2 wants "an object that is
// assignment compatible", which null is not, but the closing sentence forces
// failure on a null source only "when the source and destination types are not
// cast compatible", a qualification that would be redundant if every run-time
// null failed. iverilog does not implement $cast at all so it is no oracle;
// Verilator answers 1 and assigns null, which is what this pins.
TEST_CASE("$cast: a run-time null source assigns null and succeeds") {
    constexpr std::string_view src = R"(
        module m;
            class A; endclass
            class B extends A; endclass
            initial begin
                A a; B b; int r;
                b = new;
                a = null;
                r = $cast(b, a);
                $display("%0d %0d", r, b == null);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1\n");
}

// Two classes in unrelated hierarchies: no object can satisfy the cast, so it is
// a compile-time constant 0 that leaves the destination untouched. Single
// inheritance is what makes that conclusive.
TEST_CASE("$cast: unrelated class types always fail") {
    constexpr std::string_view src = R"(
        module m;
            class A; endclass
            class Z; int q; endclass
            initial begin
                A a; Z z; int r;
                a = new;
                z = new; z.q = 6;
                r = $cast(z, a);
                $display("%0d %0d", r, z.q);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 6\n");
}

// The cast yields a handle to the same object, so a virtual call through it
// still dispatches on the concrete class, and the properties are the ones the
// object already had.
TEST_CASE("$cast: the cast handle shares the object") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int x;
                virtual function int who(); return 1; endfunction
            endclass
            class B extends A;
                virtual function int who(); return 2; endfunction
            endclass
            initial begin
                A a; B b;
                b = new; b.x = 8;
                a = b;
                b = null;
                if (!$cast(b, a)) $display("cast failed");
                b.x = 9;
                $display("%0d %0d %0d", b.who(), a.x, a == b);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 9 1\n");
}

// A hierarchy with no virtual method at all still carries type identity, so the
// down-cast works there too -- and the shallow copy of such a hierarchy no longer
// slices, which `$cast` is what makes observable (LRM 8.12 copies the source's
// own class, not the static type of the expression).
TEST_CASE("$cast: a hierarchy with no virtual method") {
    constexpr std::string_view src = R"(
        module m;
            class P; int x; endclass
            class Q extends P; int y; endclass
            initial begin
                P p; Q q; int r;
                q = new; q.x = 3; q.y = 4;
                p = q;
                r = $cast(q, p);
                $display("%0d %0d %0d", r, q.x, q.y);
                p = new q;
                r = $cast(q, p);
                $display("%0d %0d %0d", r, q.x, q.y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 3 4\n1 3 4\n");
}

// Two specializations of one generic class are distinct types (LRM 8.25), and
// each gets its own id: neither casts into the other.
TEST_CASE("$cast: parameterized specializations are distinct types") {
    constexpr std::string_view src = R"(
        module m;
            class Base; endclass
            class C #(int N = 0) extends Base; int n = N; endclass
            initial begin
                Base b; C#(1) c1; C#(2) c2; int r;
                c1 = new;
                b  = c1;
                r  = $cast(c2, b);
                $display("%0d", r);
                r = $cast(c1, b);
                $display("%0d %0d", r, c1.n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0\n1 1\n");
}

// LRM 6.24.2: called as a task, an invalid assignment is a run-time error and
// the destination is left unchanged. Out of process because the report ends the
// run. The function form of the same cast reports nothing and answers 0.
TEST_CASE("$cast: the task form of a failed cast is a run-time error") {
    constexpr std::string_view src = "module m;\n"
                                     "    class A; endclass\n"
                                     "    class B extends A; endclass\n"
                                     "    initial begin\n"
                                     "        A a; B b;\n"
                                     "        a = new;\n"
                                     "        $display(\"before\");\n"
                                     "        $cast(b, a);\n"
                                     "        $display(\"after\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out.find("before\n") != std::string::npos);
    CHECK(run.out.find("after") == std::string::npos);
    CHECK(run.err.find("$cast: the source is not assignment compatible with the destination") != std::string::npos);
    CHECK(run.err.find("source:8") != std::string::npos);
}

// A task-form cast that succeeds reports nothing and runs on.
TEST_CASE("$cast: the task form of a successful cast is silent") {
    constexpr std::string_view src = R"(
        module m;
            class A; endclass
            class B extends A; int y; endclass
            initial begin
                A a; B b;
                b = new; b.y = 5;
                a = b;
                b = null;
                $cast(b, a);
                $display("%0d", b.y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "5\n");
}

// A class id is design-wide, keyed on the slang ClassType, not on the lowered
// Ref. It has to be: a package-scope class is lowered once per Lowerer -- the
// shared `globals` one that owns the package function's body, and each top that
// names the class -- so one class is several nominal Refs with several
// descriptors. Comparing ids rather than descriptor addresses is what lets an
// object the package function allocated cast correctly inside either top.
TEST_CASE("$cast: a package class crosses tops and Lowerers") {
    constexpr std::string_view src = R"(
        package p;
            class A; int x; endclass
            class B extends A; int y; endclass
            function automatic A make();
                B b = new;
                b.x = 1;
                b.y = 2;
                return b;
            endfunction
        endpackage
        module t1;
            import p::*;
            initial begin
                A a; B b;
                a = make();
                $display("t1 %0d %0d", $cast(b, a), b.y);
            end
        endmodule
        module t2;
            import p::*;
            initial begin
                A a; B b;
                #1;
                a = make();
                $display("t2 %0d %0d", $cast(b, a), b.x);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "t1 1 2\nt2 1 1\n");
}

// The ancestor display a cast reads is one fixed width for every class, so a
// chain deeper than it has nowhere to record its ancestors. Refused loudly
// rather than silently answering the wrong thing.
TEST_CASE("an inheritance chain deeper than the display is refused") {
    std::string src = "module m;\n    class C0; endclass\n";
    for (int k = 1; k <= 16; ++k) {
        src += "    class C" + std::to_string(k) + " extends C" + std::to_string(k - 1) + "; endclass\n";
    }
    src += "    initial begin C16 d; d = new; end\nendmodule\n";

    CHECK(fails(src).find("deeper than 16 levels") != std::string::npos);
}

// Lowering a property's TYPE recurses without bound: a class-handle property lowers
// its pointee class, whose vtable construction lowers that class's method bodies,
// and those bodies can read a property of the class still being laid out below on
// the stack. Here B's first property is a handle to A, A's virtual method reads B's
// SECOND property, and B is lowered first — so `flag` is read while B's own layout
// is mid-flight. Every index has to be assigned before the first property type is
// lowered; assigning them one at a time left `flag` unindexed.
TEST_CASE("class layout: a property type that reaches back into the same class") {
    constexpr std::string_view src = R"(
        module m;
            typedef class A;
            class B;
                A        ha;
                local bit flag;
                function int f(); return flag ? 1 : 2; endfunction
            endclass
            class A;
                virtual function int g();
                    B b = new;
                    return b.f();
                endfunction
            endclass
            initial begin
                static B b = new;
                static A a = new;
                $display("%0d %0d", b.f(), a.g());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 2\n");
}

// The same cycle across inheritance, which is what decides field INDICES rather
// than just their presence. Base holds a handle to its own derived class, so
// lowering Base's properties lays out D, whose prefix is Base's own property table
// — still empty at that moment. Copying it there gave D's `d0` the index of
// Base's `b0`, silently aliasing an inherited property with an own one. The prefix
// is rebuilt from the base chain's property symbols instead, which needs no other
// class's layout to be finished. `dd.sum()` reads the inherited pair through the
// derived body; the values separate a correct layout from an aliased one.
TEST_CASE("class layout: a base property holding a handle to its own derived class") {
    constexpr std::string_view src = R"(
        module m;
            typedef class D;
            class Base;
                int b0;
                D   hd;
                int b1;
                function int sum(); return b0 + b1; endfunction
            endclass
            class D extends Base;
                int d0 = 7;
                virtual function int all(); return sum() + d0; endfunction
            endclass
            initial begin
                static Base bb = new;
                static D    dd = new;
                bb.b0 = 1;  bb.b1 = 2;
                dd.b0 = 10; dd.b1 = 20;
                $display("%0d %0d %0d %0d", bb.sum(), dd.sum(), dd.all(), dd.d0);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 30 37 7\n");
}

// A function body is lowered on demand, at its first call, and such a body can reach
// a virtual call whose DECLARING class has not been numbered yet. Here Base's first
// property is a handle to Helper, so lowering it runs Helper's compute_vtable, which
// builds `poke` -- and `poke` virtual-calls `tag` on Base, which is still mid-layout
// below on the stack and has no slot map at all. The lookup was an unguarded `.at()`
// and threw std::out_of_range with no source location; a bare `uvm_pkg` elaboration
// aborted this way on `uvm_object::get_full_name`. The slot numbering is now done on
// demand, like function_id lowers a callee on demand.
//
// `d.tag()` and `hp.poke(d)` both have to reach the derived override: the numbering
// this produces has to agree with the one Base's own frame would have produced, not
// merely exist.
TEST_CASE("class vtable: a virtual call reached before its class is numbered") {
    constexpr std::string_view src = R"(
        module m;
            typedef class Helper;
            class Base;
                Helper h;
                virtual function int tag(); return 1; endfunction
            endclass
            class Helper;
                virtual function int poke(Base b); return b.tag(); endfunction
            endclass
            class Derived extends Base;
                virtual function int tag(); return 2; endfunction
            endclass
            initial begin
                static Base    b  = new;
                static Derived d  = new;
                static Helper  hp = new;
                $display("%0d %0d %0d", b.tag(), d.tag(), hp.poke(d));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 2 2\n");
}

// A base class's own property can hold a forward-declared handle to a class that
// EXTENDS it (UVM's uvm_sequence_item::m_parent_sequence : uvm_sequence_base,
// where uvm_sequence_base extends uvm_sequence_item -- see docs/TODO.md and
// docs/design/classes.md). Lowering the derived class recurses into its base
// FIRST; if the base's own property layout reaches back into the derived class
// before the base itself is interned, that reentrant lowering mints and fully
// registers the derived class under its OWN Ref -- correctly, matching
// ensure_vtable's reentrancy contract. The outer, still-in-flight call used to be
// unaware of this: it minted a SECOND Ref for the same class and registered it as
// "done" via compute_vtable's idempotency guard (keyed on the AST node, not the
// Ref), without ever calling set_class_desc on it. That second Ref was
// structurally valid but permanently undescribed -- exactly what crashed a real
// UVM sequence testbench with "internal: class without a descriptor"
// (uvm_sequence.svh:47), reachable from nothing more than `class C extends
// uvm_sequence;`. Checked here at the IR level (no JIT): every class the design
// registered must have every ancestor in its own display chain ALSO registered,
// which is exactly what ir/llvm/GcEmit.cpp's class_desc_global assumes when it walks
// that chain.
void check_every_class_desc_complete(const ir::Module& m) {
    const auto check_chain = [&](ir::Ref start) {
        for (ir::Ref k = start; k != ir::Ref::Invalid; k = std::get<ir::Type>(m.pool.get(k)).element) {
            CAPTURE(static_cast<uint32_t>(k));
            CHECK(m.class_desc(k) != nullptr);
        }
    };
    // Every class-typed signal's OWN class -- and its whole ancestor chain -- must
    // be registered: this is what catches the orphaned Ref itself, which (having
    // never reached set_class_desc) never appears as anyone's registered
    // ClassDesc::class_ref and so is invisible to a check that only walks
    // ALREADY-registered classes.
    for (const ir::SignalInfo& s : m.signals()) {
        if (std::get<ir::Type>(m.pool.get(s.type)).kind == ir::Type::Kind::Class) {
            check_chain(s.type);
        }
    }
    // And every ancestor of every registered class, matching class_desc_global's
    // (ir/llvm/GcEmit.cpp) own display-building walk.
    for (const ir::ClassDesc& cd : m.class_descs()) {
        check_chain(cd.class_ref);
    }
}

TEST_CASE("class registration: a base's property cycling back to its own derived "
          "class must not orphan a Ref") {
    constexpr std::string_view src = R"(
        module m;
            typedef class Derived;
            class Base;
                Derived d_link;
                virtual function int tag(); return 1; endfunction
            endclass
            class Derived extends Base;
                virtual function int tag2(); return 2; endfunction
            endclass
            initial begin
                static Derived x = new;
            end
        endmodule
    )";
    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    check_every_class_desc_complete(*r.module);
}

// A SECOND, unrelated way to orphan a class Ref -- the same internal-error class
// the fix above closed for base-class recursion recurs through a completely
// different trigger (docs/TODO.md, "'class without a descriptor' recurrence
// through the generic component registry"): lower_class_type interns a class
// (class_type_cache_) BEFORE laying out its own properties, so a property whose
// TYPE is fundamentally unsupported -- a covergroup (LRM 19) is the one real
// design hits, UVM's `apb_coverage_monitor extends uvm_subscriber#(...)` embeds
// one, forced through here by `` `uvm_component_utils`` 's eager factory-registry
// singleton (LRM 6.21) whether or not the design ever builds one -- throws AFTER
// the class is interned but BEFORE compute_vtable ever runs. That LowerError
// unwinds out of lower_class_type with no try/catch of its own; whatever caller
// eventually catches it (build_function's stub_eligible degrade, here) leaves
// class_type_cache_ still pointing at the abandoned Ref. A later, UNRELATED
// reference to the same class -- reached through a different call chain than the
// one that failed -- used to hit that cache and silently reuse the Ref as if it
// were valid: structurally well-typed, with an intact (empty) field table, but no
// vtable and no descriptor. That is exactly the shape that crashed a real
// `uvm_component_registry#(T,Tname)::create`'s `$cast(create, obj)`
// (uvm_registry.svh:116) as an unlocated "internal: class without a descriptor"
// in ir/llvm/Inst.cpp's ClassIsA case. Fixed the same way as the base-recursion
// case: lower_class_type now un-interns on the way out if anything after
// bind_class_type throws, so the SECOND reference gets its own honest,
// stub-eligible LowerError instead of silently inheriting a landmine.
//
// `body_pending_` (function_id) drains LIFO (drain_pending_bodies pops from the
// back), so the LAST vtable-forced body reserved is built FIRST. The initial
// block below declares `w` before `h`, so Wrapper's class -- and its `get`
// slot -- lowers and reserves first; Holder's class -- and its `touch` slot --
// lowers and reserves second. Draining then builds Holder::touch FIRST:
// Wrapper::get is built second and re-touches Broken's type through
// declare_static_prop for its own static property `cached`. Without the fix,
// that second attempt silently succeeds and registers `cached` as a class-typed
// signal pointing at the undescribed Ref, which check_every_class_desc_complete
// catches; with the fix, it re-throws its own LowerError before ever registering
// the signal, so `cached` never appears in the design at all and there is
// nothing left to check. `get`'s reference to `Broken` is a LOCAL VARIABLE
// inside its body, deliberately not its return type: a body-statement
// failure is what stub_eligible's degrade covers (build_function's own
// try/catch wraps `lower_stmt(sub.getBody(), b)`) -- a failure while
// lowering the RETURN TYPE itself happens earlier, outside that try/catch,
// and is a separate, still-open gap (found while writing this test; not
// this bullet's scope, since nothing here needs a stub with a poisoned
// return type to exist).
TEST_CASE("class registration: a property whose type fails after interning must "
          "not orphan a Ref for a later, unrelated reference") {
    constexpr std::string_view src = R"(
        module m;
            class Broken;
                bit sel;
                covergroup cg;
                    cp: coverpoint sel;
                endgroup
                function new();
                    cg = new();
                endfunction
            endclass
            class Wrapper;
                static Broken cached;
                virtual function void get();
                    Broken x;
                    x = cached;
                endfunction
            endclass
            class Holder;
                virtual function void touch();
                    Broken b;
                endfunction
            endclass
            initial begin
                static Wrapper w = new;
                static Holder h = new;
            end
        endmodule
    )";
    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    check_every_class_desc_complete(*r.module);
}

// -- Interface classes (LRM 8.26) --
//
// Oracle situation, measured on this workstation (docs/design/interface-classes.md):
// iverilog 13 cannot parse an `interface class` at all ("syntax error" on the
// declaration), so it is no oracle here. Verilator 5.050 implements a large subset
// and every expectation below that it can run was cross-checked against it; the two
// it gets WRONG against explicit LRM text are marked LRM-pinned at their case, so a
// later Verilator release cannot silently reclassify them.

// LRM 8.26: a handle whose declared type is an interface class holds any instance of
// an implementing class, and a call through it dispatches to that object's body.
// Cross-checked vs Verilator 5.050 (`put 3` / `done`).
TEST_CASE("interface class: dispatch through an interface handle") {
    constexpr std::string_view src = R"(
        interface class PutImp;
            pure virtual function void put(int a);
        endclass
        class Fifo implements PutImp;
            int q[$];
            virtual function void put(int a); q.push_back(a); $display("put %0d", a); endfunction
        endclass
        module m;
            initial begin
                Fifo   f = new;
                PutImp p = f;
                p.put(3);
                $display("done");
            end
        endmodule
    )";
    CHECK(run_capture(src) == "put 3\ndone\n");
}

// The intersection of interface classes (LRM 8.26) and fork V4's capture boxes,
// which arrived on separate branches and meet here for the first time. Every
// capture in this design was refused outright before V4 -- `this` reached through a
// bare property, a string property, and an interface-class-typed local -- and each
// of them now rides a GC box, so the child dispatches a VIRTUAL method through a
// captured handle, and the detached child does it after the method that spawned it
// has returned. Cross-checked vs Verilator 5.050.
TEST_CASE("interface class: a fork child dispatches through a captured handle") {
    constexpr std::string_view src = R"(
        interface class PutImp;
            pure virtual function void put(int a);
        endclass
        class Fifo implements PutImp;
            int    n   = 0;
            string tag = "f";
            virtual function void put(int a);
                n = n + a;
                $display("put %0d n=%0d", a, n);
            endfunction
            // Captures `this` through a bare property, then calls a virtual method
            // on it and reads a string property -- neither of which the old
            // packed-slot ref ABI could carry.
            task go();
                fork
                    #1 begin put(5); $display("child n=%0d tag=%s", n, tag); end
                    #2 $display("later n=%0d", n);
                join
                $display("after n=%0d", n);
            endtask
            // A detached child capturing an interface-class-TYPED automatic. It
            // dispatches at #3, after this activation has returned, which is the
            // lifetime the box exists for.
            task spawn();
                PutImp p = this;
                fork
                    #3 begin p.put(7); $display("detached n=%0d", n); end
                join_none
            endtask
        endclass
        module m;
            initial begin
                Fifo   f;
                PutImp p;
                f = new;
                p = f;
                p.put(3);
                f.spawn();
                f.go();
                #5 $display("end n=%0d %p", f.n, f.tag);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "put 3 n=3\n"
          "put 5 n=8\n"
          "child n=8 tag=f\n"
          "later n=8\n"
          "after n=8\n"
          "put 7 n=15\n"
          "detached n=15\n"
          "end n=15 \"f\"\n");
}

// `implements` inherits nothing (LRM 8.26.2), so a class that implements an
// interface and is never used through one is an ordinary class. This lowered
// correctly even before interface classes were supported -- the type guard fired
// only on an interface-TYPED entity -- and this case pins that it still does.
// Cross-checked vs Verilator 5.050.
TEST_CASE("interface class: an implements clause alone changes nothing") {
    constexpr std::string_view src = R"(
        interface class PutImp;
            pure virtual function void put(int a);
        endclass
        class Fifo implements PutImp;
            virtual function void put(int a); $display("put %0d", a); endfunction
        endclass
        module m;
            initial begin
                Fifo f = new;
                f.put(7);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "put 7\n");
}

// LRM 8.26.6.1: one implementation satisfies every same-named prototype of every
// implemented interface -- which is exactly what keying the interface-method table
// by NAME expresses. Both handles reach the one body.
// Cross-checked vs Verilator 5.050 (`1 1`).
TEST_CASE("interface class: two interfaces sharing a method name") {
    constexpr std::string_view src = R"(
        interface class I1; pure virtual function bit f(); endclass
        interface class I2; pure virtual function bit f(); endclass
        class C implements I1, I2;
            virtual function bit f(); return 1; endfunction
        endclass
        module m;
            initial begin
                C  c = new;
                I1 a = c;
                I2 b = c;
                $display("%0b %0b", a.f(), b.f());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1\n");
}

// LRM 8.26.2: an interface class may extend one or more interface classes, and the
// implementer must satisfy the inherited prototypes too. A prototype inherited by an
// interface is a TransparentMemberSymbol in its scope, invisible to
// membersOfType<MethodPrototypeSymbol>, so the closure walk (not the member walk) is
// what finds it. Both the derived and the parent interface handle dispatch.
TEST_CASE("interface class: extends, and dispatch through a parent interface") {
    constexpr std::string_view src = R"(
        interface class A; pure virtual function int a(); endclass
        interface class B extends A; pure virtual function int b(); endclass
        class C implements B;
            virtual function int a(); return 1; endfunction
            virtual function int b(); return 2; endfunction
        endclass
        module m;
            initial begin
                C c = new;
                B bh = c;
                A ah = c;
                $display("%0d %0d %0d", bh.a(), bh.b(), ah.a());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 2 1\n");
}

// LRM 8.26.6.3: a diamond merges one copy of the shared interface's symbols, so
// nothing conflicts and the shared parameter is reachable through `::`.
// Cross-checked vs Verilator 5.050 (`7 1 2 7 64`).
TEST_CASE("interface class: a diamond and an inherited parameter") {
    constexpr std::string_view src = R"(
        interface class Base; parameter SIZE = 64; pure virtual function int f(); endclass
        interface class E1 extends Base; pure virtual function int g1(); endclass
        interface class E2 extends Base; pure virtual function int g2(); endclass
        interface class E3 extends E1, E2; endclass
        class Impl implements E3;
            virtual function int f(); return 7; endfunction
            virtual function int g1(); return 1; endfunction
            virtual function int g2(); return 2; endfunction
        endclass
        module m;
            initial begin
                Impl i = new;
                E3   h = i;
                Base bh = i;
                $display("%0d %0d %0d %0d %0d", h.f(), h.g1(), h.g2(), bh.f(), Base::SIZE);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7 1 2 7 64\n");
}

// LRM 8.26.2, and the LRM's own example (p. 209): an inherited virtual method
// provides the implementation of an interface method, and a subclass implicitly
// implements everything its superclass implements.
//
// **LRM 8.26.2 only.** Verilator 5.050 REJECTS this legal design: "Class 'Ext'
// implements 'I' but is missing implementation for 'f'". slang's flattened
// `getImplementedInterfaces()` has the same blind spot -- it is written only for the
// class carrying the `implements` clause -- which is why the interface closure here
// unions the whole base chain (docs/design/interface-classes.md).
TEST_CASE("interface class: the implementation comes from a base class") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int f(); endclass
        class Base; virtual function int f(); return 4; endfunction endclass
        class Ext extends Base implements I; endclass
        class Deeper extends Ext; endclass
        module m;
            initial begin
                Ext    e = new;
                Deeper dd = new;
                I      i = e;
                I      j = dd;
                $display("%0d %0d", i.f(), j.f());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4 4\n");
}

// LRM 8.26.7: a virtual class may partially implement an interface by re-declaring
// the remaining prototypes as pure; a subclass completes it. The re-declared slot
// takes the same prototype-built stub an abstract class's pure slot does.
// Cross-checked vs Verilator 5.050 (`1 2`).
TEST_CASE("interface class: partial implementation in a virtual class") {
    constexpr std::string_view src = R"(
        interface class I;
            pure virtual function int a();
            pure virtual function int b();
        endclass
        virtual class Half implements I;
            virtual function int a(); return 1; endfunction
            pure virtual function int b();
        endclass
        class Full extends Half;
            virtual function int b(); return 2; endfunction
        endclass
        module m;
            initial begin
                Full h = new;
                I    i = h;
                $display("%0d %0d", i.a(), i.b());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 2\n");
}

// LRM 8.26 / 8.26.6.3: each specialization of a parameterized interface class is a
// distinct interface type, and slang monomorphizes both sides, so this needs no
// machinery beyond the nominal class Ref each specialization already gets.
// Cross-checked vs Verilator 5.050 (`put 9`).
TEST_CASE("interface class: a parameterized interface and implementer") {
    constexpr std::string_view src = R"(
        interface class PutImp#(type T = logic);
            pure virtual function void put(T a);
        endclass
        class Fifo#(type T = logic) implements PutImp#(T);
            virtual function void put(T a); $display("put %0d", a); endfunction
        endclass
        module m;
            initial begin
                Fifo#(int)   f = new;
                PutImp#(int) p = f;
                p.put(9);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "put 9\n");
}

// LRM 8.26.1: an interface class may declare types and parameters, which are NOT
// inherited by an implementing class and so are reached through `::` (8.26.3).
TEST_CASE("interface class: typedef and parameter through the class scope operator") {
    constexpr std::string_view src = R"(
        interface class IntfC;
            typedef enum {ONE, TWO, THREE} t1_t;
            parameter int W = 3;
            pure virtual function t1_t f();
        endclass
        class A implements IntfC;
            virtual function IntfC::t1_t f(); return IntfC::TWO; endfunction
        endclass
        module m;
            initial begin
                A     a = new;
                IntfC h = a;
                $display("%0d %0d", h.f(), IntfC::W);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 3\n");
}

// A `pure virtual task` in an interface class dispatches over the coroutine ABI and
// may consume time: the interface-method table entry holds the override's ramp, the
// same way an ordinary virtual task slot does.
TEST_CASE("interface class: a pure virtual task consumes time through the handle") {
    constexpr std::string_view src = R"(
        interface class Drv; pure virtual task run(int n); endclass
        class D implements Drv;
            virtual task run(int n); #(n) $display("ran @%0t", $time); endtask
        endclass
        module m;
            initial begin
                D   d = new;
                Drv h = d;
                h.run(5);
                $display("after @%0t", $time);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "ran @5\nafter @5\n");
}

// LRM 8.26.5: it is legal to cast BETWEEN interface class variables when the actual
// object satisfies the destination -- the LRM's own `$cast(get_ref, put_ref)`.
//
// **LRM 8.26.5 only.** Verilator 5.050 folds this to a guaranteed failure
// (`%Warning-CASTCONST: $cast will always return zero`) and then dereferences null at
// run time; slang emits the same wrong verdict as a warning, which clotho drops for
// an interface operand (docs/design/interface-classes.md).
TEST_CASE("interface class: $cast between two interface handles") {
    constexpr std::string_view src = R"(
        interface class PutImp; pure virtual function void put(int a); endclass
        interface class GetImp; pure virtual function int get(); endclass
        class Fifo implements PutImp, GetImp;
            int v;
            virtual function void put(int a); v = a; endfunction
            virtual function int get(); return v; endfunction
        endclass
        module m;
            initial begin
                Fifo   f = new;
                PutImp p = f;
                GetImp g;
                int    ok;
                p.put(5);
                ok = $cast(g, p);
                $display("cast %0d get %0d", ok, g.get());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "cast 1 get 5\n");
}

// LRM 8.26.5: a cast FROM an interface handle to a class type is the ordinary
// display test -- the object behind an interface handle is always a real class. The
// destination need not itself implement the interface (`Base` does not), which is
// precisely the case the old "unrelated types always fail" fold got wrong.
TEST_CASE("interface class: $cast from an interface handle to a class") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        class Base; endclass
        class Derived extends Base implements I;
            virtual function int v(); return 3; endfunction
        endclass
        module m;
            initial begin
                Derived dd = new;
                I       h = dd;
                Base    b;
                Derived d2;
                int     r1, r2;
                r1 = $cast(b, h);
                r2 = $cast(d2, h);
                $display("%0d %0d %0d", r1, r2, d2.v());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 3\n");
}

// A miss answers 0 and leaves the destination alone; a run-time null source succeeds
// and assigns null, the same reading LRM 8.16 gets here (8.26.5 defers to it).
TEST_CASE("interface class: $cast miss and null source") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        interface class J; pure virtual function int w(); endclass
        class OnlyI implements I; virtual function int v(); return 1; endfunction endclass
        module m;
            initial begin
                OnlyI o = new;
                I     h = o;
                I     hn = null;
                J     j;
                J     jn;
                int   r1, r2;
                r1 = $cast(j, h);
                r2 = $cast(jn, hn);
                $display("miss %0d null %0d", r1, r2);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "miss 0 null 1\n");
}

// The bitmap is one bit per interface class in the design, so an id past the first
// word exercises the word index of the implements test. 70 interfaces, and the
// handles taken are in the second word.
TEST_CASE("interface class: an interface id in the second bitmap word") {
    constexpr std::string_view src = R"(
        interface class I0;  pure virtual function int f0();  endclass
        interface class I64; pure virtual function int f64(); endclass
        interface class I65; pure virtual function int f65(); endclass
        class Big implements I0, I64, I65;
            virtual function int f0();  return 0;  endfunction
            virtual function int f64(); return 64; endfunction
            virtual function int f65(); return 65; endfunction
        endclass
        class Small implements I0;
            virtual function int f0(); return 1; endfunction
        endclass
        module m;
            initial begin
                Big   bg = new;
                Small sm = new;
                I0    a = bg;
                I65   b = bg;
                I65   miss;
                I0    c = sm;
                int   r1, r2;
                r1 = $cast(miss, a);
                r2 = $cast(miss, c);
                $display("%0d %0d %0d %0d", b.f65(), a.f0(), r1, r2);
            end
        endmodule
    )";
    // `a` and `c` are both I0 handles; only the Big object also implements I65.
    CHECK(run_capture(src) == "65 0 1 0\n");
}

// An interface-typed handle is an ordinary 64-bit handle: identity, `null` and
// argument passing all reuse the scalar path, and an interface-typed class property
// and return value work like any other handle.
TEST_CASE("interface class: identity, arguments, properties") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        class C implements I; int x; virtual function int v(); return x; endfunction endclass
        class Holder; I held; function I get(); return held; endfunction endclass
        module m;
            function automatic int use_it(I arg);
                return arg.v() * 2;
            endfunction
            initial begin
                C      c;
                Holder hd;
                I      h1, h2, hn;
                c = new; c.x = 21;
                hd = new;
                hd.held = c;
                h1 = c; h2 = c; hn = null;
                $display("%0d %0d %0d %0d %0d",
                         use_it(c), hd.get().v(), h1 == h2, h1 == hn, hn == null);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "42 21 1 0 1\n");
}

// An object reachable only through interface-typed handles is traced: the handle is
// a class handle whatever its declared type, and the concrete object's own trace map
// applies at the other end. Run under both collection cadences.
TEST_CASE("interface class: objects held only through interface handles survive") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        class Obj implements I;
            int x;
            virtual function int v(); return x; endfunction
        endclass
        module m;
            initial begin
                I   q[$];
                Obj o;
                int total = 0;
                // `o` is declared outside the loop deliberately: a declaration with
                // an initializer inside a procedural block has STATIC lifetime (LRM
                // 6.21), so `Obj o = new;` in the body would allocate one object and
                // push 200 handles to it.
                for (int k = 0; k < 200; k++) begin
                    o = new;
                    o.x = k;
                    q.push_back(o);
                end
                o = null;
                foreach (q[k]) total += q[k].v();
                $display("total %0d size %0d", total, q.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "total 19900 size 200\n");
}

// LRM 8.26.9: "A randomize() method call shall be legal with interface class
// handles." The two reserved randomization entry points are numbered per hierarchy,
// so an interface handle cannot reach them by slot -- they get design-wide interface
// indices under their reserved names instead.
TEST_CASE("interface class: randomize() through an interface handle") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        class Obj implements I;
            rand bit [7:0] x;
            virtual function int v(); return x; endfunction
        endclass
        module m;
            initial begin
                Obj o = new;
                I   h = o;
                int ok = h.randomize();
                $display("ok %0d same %0d", ok, o.x == h.v());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "ok 1 same 1\n");
}

// The same dispatch from two instances of one module: the stub that types it
// serves every class implementing the interface, so neither instance owns it.
TEST_CASE("interface class: randomize() through an interface handle in two instances") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        class Obj implements I;
            rand bit [7:0] x;
            virtual function int v(); return x; endfunction
        endclass
        module m;
            initial begin
                Obj o = new;
                I   h = o;
                int ok = h.randomize();
                $display("ok %0d same %0d", ok, o.x == h.v());
            end
        endmodule
        module top;
            m u0();
            m u1();
        endmodule
    )";
    CHECK(run_capture(src) == "ok 1 same 1\nok 1 same 1\n");
}

// LRM 8.26.9: "Use of rand_mode and constraint_mode shall not be legal" through an
// interface class handle. slang installs both built-ins on every class including an
// interface one, so the refusal is clotho's.
TEST_CASE("interface class: rand_mode through an interface handle is refused") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        class Obj implements I; rand bit [3:0] x; virtual function int v(); return x; endfunction endclass
        module m;
            initial begin
                Obj o = new;
                I   h = o;
                h.rand_mode(0);
            end
        endmodule
    )";
    CHECK(fails(src).find("rand_mode through an interface class handle is not legal") != std::string::npos);
}

// `%p` of a class handle prints `null` or the handle's own class name, and an
// interface-typed handle is no different: the name printed is the STATIC type's, so
// an `I` handle holding a `C` prints `I`. That falls out of `handle_p_name` taking
// the handle's declared class, and it is the same implementation-defined choice
// recorded for an ordinary handle — LRM 21.2.1.6 says nothing about handles beyond
// `null`.
TEST_CASE("interface class: %p of an interface handle prints its declared name") {
    constexpr std::string_view src = R"(
        interface class I; pure virtual function int v(); endclass
        class C implements I; virtual function int v(); return 1; endfunction endclass
        module m;
            initial begin
                C c;
                I h, hn;
                c = new;
                h = c;
                hn = null;
                $display("%p %p %p", h, hn, c);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "I null C\n");
}

// -- Change-notifier layout (LRM 9.4.2, docs/design/classes.md) --------------
//
// A property some `@` / `wait` in the design waits on carries a hidden
// `event`-typed sibling property per waited edge -- its change notifier. These
// cases pin the two layout properties the design rests on: a class nothing waits
// on is bit-identical to before the feature existed, and a notifier sits
// immediately after its property so a base class's flattened layout stays a
// prefix of every derived class's.

// The field names of the one class type in a design's signal table.
std::vector<std::string> class_field_names(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    const ir::Module& m = *r.module;
    for (const ir::SignalInfo& s : m.signals()) {
        const auto& t = std::get<ir::Type>(m.pool.get(s.type));
        if (t.kind != ir::Type::Kind::Class) {
            continue;
        }
        std::vector<std::string> out;
        for (const ir::Field& f : m.pool.struct_fields(t.fields_id)) {
            out.emplace_back(m.pool.field_name(f));
        }
        return out;
    }
    return {};
}

// The zero-cost claim, asserted rather than argued: a class no `@` / `wait`
// names gains NO field. Every property of the design below is written, and one
// is even the same `bit on` the waiting case uses -- what differs is only that
// nothing waits on it.
TEST_CASE("a class with no waited-on property carries no change notifier") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class C;
                bit on;
                int n;
                task bump(); on = 1; n++; endtask
            endclass
            C c;
            initial begin c = new; c.bump(); $display("n=%0d on=%b", c.n, c.on); end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "on", "n" });
}

// The same class, with one property waited on: exactly one notifier appears, it
// sits immediately after the property it belongs to, and the property nothing
// waits on (`n`) is untouched.
TEST_CASE("a waited-on class property carries one notifier, placed after it") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class C;
                bit on;
                int n;
                task bump(); on = 1; n++; endtask
                task w(); @on; $display("woke"); endtask
            endclass
            C c;
            initial begin c = new; fork c.w(); join_none #1 c.bump(); #1; end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "on", "$chg.on", "n" });
}

// Only the edges the design actually uses are laid out, so `@(posedge f)` alone
// costs one notifier and not three. The suffix says which edge each one serves.
TEST_CASE("only the waited edges of a class property get notifiers") {
    const std::vector<std::string> pos = class_field_names(R"(
        module m;
            class C;
                logic f;
                task w(); @(posedge f); $display("p"); endtask
            endclass
            C c;
            initial begin c = new; fork c.w(); join_none #1 c.f = 1; #1; end
        endmodule
    )");
    CHECK(pos == std::vector<std::string>{ "f", "$chg.f.pos" });

    const std::vector<std::string> both = class_field_names(R"(
        module m;
            class C;
                logic f;
                task p(); @(posedge f); $display("p"); endtask
                task a(); @f; $display("a"); endtask
            endclass
            C c;
            initial begin c = new; fork c.p(); join_none fork c.a(); join_none #1 c.f = 1; #1; end
        endmodule
    )");
    CHECK(both == std::vector<std::string>{ "f", "$chg.f.pos", "$chg.f" });
}

// Prefix layout (LRM 8.13): the base's flattened table must remain a prefix of
// the derived class's, notifiers included, because a base-class method writes an
// inherited property -- and fires its notifier -- at its BASE-relative field
// index. Appending notifiers after all properties would break exactly that.
TEST_CASE("an inherited property's notifier keeps the base's field index") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class B;
                bit on;
                int pad;
                function void hit(); on = 1; endfunction
            endclass
            class D extends B;
                int extra;
                task w(); @on; $display("woke %0t", $time); endtask
            endclass
            D d;
            initial begin d = new; fork d.w(); join_none #1 d.hit(); #1; end
        endmodule
    )");
    // B's own layout is { on, $chg.on, pad } -- a prefix of this.
    CHECK(f == std::vector<std::string>{ "on", "$chg.on", "pad", "extra" });
}

// And the write from the base method actually reaches the derived object's
// waiter, which is the behaviour the layout invariant exists to protect.
TEST_CASE("a base-class method writing an inherited property wakes a derived waiter") {
    constexpr std::string_view src = R"(
        module m;
            class B;
                bit on;
                function void hit(); on = 1; endfunction
            endclass
            class D extends B;
                task w(); @on; $display("woke %0t", $time); endtask
            endclass
            D d;
            initial begin
                d = new;
                fork d.w(); join_none
                #1 d.hit();
                #1;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "woke 1\n");
}

// The same zero-cost line for a CONTAINER property. The class below mutates its
// queue through the full method surface and gains NO field, because nothing waits
// on it: the mutation notify is per waited property, so an unwaited container
// pays neither a field nor a fire at any of its mutation sites.
TEST_CASE("a class with a container property nothing waits on carries no notifier") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class C;
                int q[$];
                int n;
                function void churn();
                    q.push_back(1);
                    q.push_front(2);
                    q[0] = 3;
                    q.delete();
                    n++;
                endfunction
            endclass
            C c;
            initial begin c = new; c.churn(); $display("n=%0d s=%0d", c.n, c.q.size()); end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "q", "n" });
}

// The same class with one `wait` on the queue: exactly ONE notifier, any-change
// only (a container can carry no edge notifier, since `@` over one is refused),
// placed immediately after the property it serves. `n` gains nothing.
TEST_CASE("a waited-on container class property carries one any-change notifier") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class C;
                int q[$];
                int n;
                function void churn(); q.push_back(1); n++; endfunction
                task w(); wait(q.size() > 0); $display("woke"); endtask
            endclass
            C c;
            initial begin c = new; fork c.w(); join_none #1 c.churn(); #1; end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "q", "$chg.q", "n" });
}

// Prefix layout holds for a container notifier too: the base's flattened table,
// notifier included, is a prefix of the derived class's. A base-class method
// mutates the queue at its base-relative index, so a moved notifier would fire
// whatever field happened to sit there.
TEST_CASE("a container notifier keeps the base layout a prefix of the derived one") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class B;
                int q[$];
                int pad;
                function void add(int v); q.push_back(v); endfunction
            endclass
            class D extends B;
                int extra;
                task w(); wait(q.size() > 0); $display("woke"); endtask
            endclass
            D d;
            initial begin d = new; fork d.w(); join_none #1 d.add(1); #1; end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "q", "$chg.q", "pad", "extra" });
}

// -- Change-notifier layout for SCALAR properties (LRM 9.4.2) ----------------
//
// The zero-cost claim again, on the types the third rung added. The same class is
// pinned on both sides of the line: every property is written in both designs, and
// what differs is only whether something waits.

TEST_CASE("a class with no waited-on scalar property carries no change notifier") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class C;
                C      h;
                string s;
                real   r;
                int    n;
                task churn(); h = null; s = "x"; r = 1.5; n++; endtask
            endclass
            C c;
            initial begin c = new; c.churn(); $display("n=%0d s=%s", c.n, c.s); end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "h", "s", "r", "n" });
}

// The same class with each scalar property waited on: exactly one notifier per
// property, each immediately after the property it belongs to, and `n` -- which
// nothing waits on -- still bare. One field and never three, because an edge on
// these types is not a thing the language admits (see event_test).
TEST_CASE("waited-on scalar properties each carry one any-change notifier") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class C;
                C      h;
                string s;
                real   r;
                int    n;
                task churn(); h = null; s = "x"; r = 1.5; n++; endtask
                task w();
                    fork begin wait (h == null); end join_none
                    fork begin @s; end join_none
                    fork begin @(r); end join_none
                endtask
            endclass
            C c;
            initial begin c = new; fork c.w(); join_none #1 c.churn(); #1; end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "h", "$chg.h", "s", "$chg.s", "r", "$chg.r", "n" });
}

// A chandle and a virtual interface handle are notified on the same footing, which
// is the half of the chandle story SystemVerilog can express without DPI (there is
// no way to MAKE a non-null chandle otherwise).
TEST_CASE("a waited-on chandle and virtual interface property each carry a notifier") {
    const std::vector<std::string> f = class_field_names(R"(
        interface layout_if; logic c; endinterface
        module m;
            layout_if bi();
            class C;
                chandle           ch;
                virtual layout_if v;
                int               pad;
                task w();
                    fork begin wait (ch == null); end join_none
                    fork begin wait (v != null); end join_none
                endtask
            endclass
            C c;
            initial begin c = new; fork c.w(); join_none #1 c.v = bi; #1; end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "ch", "$chg.ch", "v", "$chg.v", "pad" });
}

// Prefix layout (LRM 8.13) with a scalar notifier in place: the base's flattened
// table must stay a prefix of the derived class's, because a base-class method
// writes the inherited property -- and fires its notifier -- at its BASE-relative
// field index. B's own layout is { h, $chg.h, pad }.
TEST_CASE("an inherited scalar property's notifier keeps the base's field index") {
    const std::vector<std::string> f = class_field_names(R"(
        module m;
            class B;
                B   h;
                int pad;
                function void hit(); h = null; endfunction
            endclass
            class D extends B;
                int extra;
                task w(); wait (h == null); $display("woke %0t", $time); endtask
            endclass
            D d;
            initial begin d = new; d.h = new; fork d.w(); join_none #1 d.hit(); #1; end
        endmodule
    )");
    CHECK(f == std::vector<std::string>{ "h", "$chg.h", "pad", "extra" });
}

// -- Wide properties on collected objects (alignment regression) ---------------
//
// IRBuilder's default load/store claim is the value type's ABI alignment, 16 for
// the i128 plane of a 33..64-bit 4-state (or any >=128-bit) slot, and x86-64
// lowers a wide equality compare of such loads to an ALIGNED vector move
// (vmovdqa, #GP on a misaligned address). A claim the pointer cannot back up is
// then a silent SIGSEGV, first hit by UVM's waited-on wide properties through a
// handle that was 8 mod 16. clamp_unproven_align (ir/llvm/LlvmBackend.cpp) clamps
// every claim the pointer cannot prove. Both cases assert the VALUE, not just
// survival.

// The UVM shape: a store to a waited-on `logic [63:0]` property emits the
// change-notifier's full-plane old/new compare (i128 loads off the handle).
TEST_CASE("waiting on a 64-bit 4-state property of a collected object") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                logic [63:0] x;
            endclass
            C c;
            initial begin
                c = new();
                c.x = 64'h1;
                #1 c.x = 64'h123;
            end
            initial begin
                #0;
                wait (c.x == 64'h123);
                $display("got %0h", c.x);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "got 123\n");
}

// The 2-state sibling: comparing bit[127:0] properties of two objects loads each
// i128 slot whole. The assignment and the compare sit in different processes so
// no store-forwarding folds the compare away.
TEST_CASE("comparing 128-bit 2-state properties of two collected objects") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                bit [127:0] y;
            endclass
            C a;
            C b;
            initial begin
                a = new();
                b = new();
                a.y = 128'hdead_beef_0000_0001;
                b.y = 128'hdead_beef_0000_0001;
            end
            initial begin
                #1;
                if (a.y == b.y) $display("EQ");
                else $display("NE");
            end
        endmodule
    )";
    CHECK(run_capture(src) == "EQ\n");
}

// The memcpy sibling: assigning an unpacked struct with an i128 leaf between
// class properties is one memcpy claiming the aggregate's ABI alignment (16) on
// both ends (emit_agg_storage_copy), which codegen expands inline with the same
// aligned vector moves -- so the intrinsic claims are clamped like the direct
// loads.
TEST_CASE("copying a wide-leaf struct property between collected objects") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { logic [63:0] v; int tag; } rec_t;
            class C;
                rec_t r;
            endclass
            C a;
            C b;
            initial begin
                a = new();
                b = new();
                a.r.v = 64'hfeed_0000_0000_0007;
                a.r.tag = 7;
            end
            initial begin
                #1;
                b.r = a.r;
                $display("%0h %0d", b.r.v, b.r.tag);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "feed000000000007 7\n");
}

// A subroutine default argument is bound in the scope of the DECLARATION (LRM
// 13.5.3), so an implicit `this` inside one — a bare method call or property
// reference of the callee's class — names the CALL's receiver, never the
// caller's own `this`. Lowered with the caller's `this`, the default read the
// wrong object: same-name properties aliased silently.
TEST_CASE("default argument calling the receiver's own method") {
    constexpr std::string_view src = R"(
        module m;
            class producer;
                int amount = 7;
                function int dflt();
                    return amount;
                endfunction
                function int take(int n = dflt());
                    return n;
                endfunction
            endclass
            class consumer;
                int amount = 1;
                producer p;
                function new();
                    p = new;
                endfunction
                function int go();
                    return p.take(); // dflt() must run on p (7), not on this (1)
                endfunction
            endclass
            initial begin
                consumer c = new;
                $display("%0d", c.go());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7\n");
}

// The easyUVM begin_event.trigger() SIGSEGV shape: the default's VIRTUAL call,
// dispatched with the caller's `this`, indexed the callee class's slot number
// past the end of the caller class's smaller vtable — a garbage function
// pointer into adjacent constant data, executed. The receiver fix makes the
// slot and the object describe one class again.
TEST_CASE("default argument virtually dispatching past the caller's vtable") {
    constexpr std::string_view src = R"(
        module m;
            class rich;
                int base = 40;
                virtual function void v0(); endfunction
                virtual function void v1(); endfunction
                virtual function void v2(); endfunction
                virtual function void v3(); endfunction
                virtual function void v4(); endfunction
                virtual function void v5(); endfunction
                virtual function void v6(); endfunction
                virtual function void v7(); endfunction
                virtual function int dflt();
                    return base + 2;
                endfunction
                virtual function int take(int n = dflt());
                    return n;
                endfunction
            endclass
            class lean;
                rich r;
                function new();
                    r = new;
                endfunction
                virtual function int go();
                    return r.take(); // dflt()'s slot does not exist in lean's vtable
                endfunction
            endclass
            initial begin
                lean c = new;
                $display("%0d", c.go());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "42\n");
}

// Sibling shapes of the same receiver-binding site: a default that READS a
// property (no call), a default on a TASK, and a call made from module scope,
// where there is no enclosing `this` at all (previously a compile refusal:
// "class method call without an object handle is not supported").
TEST_CASE("default argument reading the receiver's property, task and module-scope callers") {
    constexpr std::string_view src = R"(
        module m;
            class producer;
                int amount = 5;
                function int take(int n = amount);
                    return n;
                endfunction
                task fetch(output int o, input int n = amount);
                    o = n;
                endtask
            endclass
            class consumer;
                int amount = 1;
                function int go(producer p);
                    return p.take();  // property-read default, other class's method
                endfunction
                task run(producer p, output int o);
                    p.fetch(o);       // task default, other class's task
                endtask
            endclass
            initial begin
                producer p = new;
                consumer c = new;
                int direct, via_task;
                p.fetch(direct);      // task default, no enclosing method at all
                c.run(p, via_task);
                $display("%0d %0d %0d %0d", p.take(), c.go(p), direct, via_task);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "5 5 5 5\n");
}

// A defaulted CONSTRUCTOR argument evaluates against the object under
// construction: its default may call a method of the class, which reads the
// property initializers already applied (LRM 8.7 ordering). Also pins the
// unchanged bare-call case: a default evaluated for a call on the SAME object.
TEST_CASE("default argument of a constructor and of a bare same-object call") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int seed = 30;
                int got;
                function int dflt();
                    return seed + 3;
                endfunction
                function new(int x = dflt());
                    got = x;
                endfunction
                function int take(int n = dflt());
                    return n;
                endfunction
                function int self_call();
                    return take(); // same object: receiver == this
                endfunction
            endclass
            initial begin
                A a = new;
                $display("%0d %0d", a.got, a.self_call());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "33 33\n");
}

// Regression (LRM 8.6): "A class's properties are freely and broadly
// available to the methods of the class", with no declaration-order
// caveat -- an explicit exception to SV's general declare-before-use default
// (LRM 3.13 / 6.21). `show()` reads `x` before `x`'s own declaration
// textually; this used to fail to even compile, with "identifier 'x' used
// before its declaration", because slang's scope-chain walk-up anchored the
// search to `show()`'s own declaration position instead of the class's.
TEST_CASE("class method: a property declared later in the class stays visible") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                function void show(); $display("%0d", x); endfunction
                int x;
                function new(); x = 5; endfunction
            endclass
            initial begin C c = new(); c.show(); end
        endmodule
    )";
    CHECK(run_capture(src) == "5\n");
}

// The paired control: the ordinary, already-working shape (property declared
// BEFORE the method that reads it) stays unaffected by the fix above.
TEST_CASE("class method: a property declared earlier in the class stays visible") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                int x;
                function void show(); $display("%0d", x); endfunction
                function new(); x = 5; endfunction
            endclass
            initial begin C c = new(); c.show(); end
        endmodule
    )";
    CHECK(run_capture(src) == "5\n");
}

// Scope guard: LRM 8.6's exception is specific to a CLASS's own members. An
// ordinary procedural block at module scope must still enforce the general
// declare-before-use default -- the fix must not have widened the walk-up
// past class boundaries.
TEST_CASE("class method: general declare-before-use still applies outside a class") {
    constexpr std::string_view src = R"(
        module m;
            initial $display("%0d", y);
            int y;
        endmodule
    )";
    CHECK(fails(src).find("used before its declaration") != std::string::npos);
}

// Scope guard: the exception is per-class, not global. A method of `c1` must
// not resolve an unqualified name that only exists as a later-declared member
// of an unrelated sibling class `c2` -- that would be the walk-up leaking
// across a class boundary rather than stopping at its own class's scope.
TEST_CASE("class method: cannot forward-reference a member of an unrelated, later-declared class") {
    constexpr std::string_view src = R"(
        module m;
            class c1;
                function int f(); return z; endfunction
            endclass
            class c2;
                int z = 42;
            endclass
            initial begin c1 i = new(); $display("%0d", i.f()); end
        endmodule
    )";
    CHECK(fails(src).find("use of undeclared identifier 'z'") != std::string::npos);
}

// Regression (LRM 19.4/19.5, 8.11): the same forward-reference freedom
// extends to a covergroup's coverpoint/cross/iff/event expressions embedded
// in a class -- "Class members can be used in coverpoint expressions". The
// coverpoint here reads `analysis_txn`, a property declared textually AFTER
// the covergroup (the shape of a real corpus hit,
// uvm-examples/apb_coverage_monitor.svh's `OPCODE: coverpoint
// analysis_txn.we` preceding `apb_seq_item analysis_txn;`). Before the slang
// patch this failed to resolve the name at all, with "identifier
// 'analysis_txn' used before its declaration".
//
// Now that functional coverage lowers (docs/design/functional-coverage.md), the
// whole shape compiles and samples: the class covers the txn its own handle
// names, through the `this` the covergroup captured in the constructor. The
// coverpoint is 4 bits wide with no explicit bins, so LRM 19.5.3 gives it 16
// automatic bins and one sample of we == 0 covers one of them.
TEST_CASE("covergroup: a coverpoint may reference a property declared later in the class") {
    constexpr std::string_view src = R"(
        module m;
            class txn; bit [3:0] we; endclass
            class mon;
                covergroup cg;
                    OPCODE: coverpoint analysis_txn.we;
                endgroup
                txn analysis_txn;
                function new(); analysis_txn = new(); cg = new(); endfunction
            endclass
            initial begin
                mon m = new();
                m.cg.sample();
                $display("cov=%0f", m.cg.get_inst_coverage());
                $finish;
            end
        endmodule
    )";
    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(r.diagnostic_text().find("used before its declaration") == std::string::npos);
}

// LRM 20.2: $finish ends the simulation, so nothing after it runs. Here it is
// reached through a virtual call inside a non-virtual function, whose caller
// once ran on past it and printed the value the abandoned call left behind
// ("after r=-1974075551"). Icarus Verilog 13 prints "after r=11": it lets the
// current thread run until it blocks, which Clotho's cooperative $finish does
// not (docs/design/cooperative-finish.md).
TEST_CASE("a $finish reached through a virtual call stops every caller") {
    CHECK(run_capture(R"(
        class Base;
          virtual function int f();
            return 1;
          endfunction
        endclass
        class Der extends Base;
          virtual function int f();
            $finish;
            return 2;
          endfunction
        endclass
        module top;
          function automatic int g(Base b);
            return b.f() + 10;
          endfunction
          initial begin
            static Der d = new;
            int r;
            $display("before");
            r = g(d);
            $display("after r=%0d", r);
          end
        endmodule
    )") == "before\n");
}

// A static property (LRM 8.9) of a class declared in `$unit` or a package is one
// slot for the design (LRM 6.8: no instance multiplicity there), whichever way it
// is reached. The class's methods are lowered once on the shared globals
// Lowerer while `obj.p` / `C::p` in a module lower on that module's, and an
// uninitialized property -- not queued by the eager initializer pass -- was
// declared on whichever side got there first, so the two sides read and wrote
// different storage. Expectations are the LRM text (8.9, 6.21); Icarus Verilog 13
// agrees on `obj.p` and on the two-top form but cannot parse `C::p`.
TEST_CASE("static property of a $unit class is one slot for methods, obj.p and C::p") {
    CHECK(run_capture(R"(
        class C;
            static int i;
            static string name;
            static int q[$];
            function void set(int v); i = v; endfunction
            function int get(); return i; endfunction
            function void bump(); this.i = this.i + 1; endfunction
            function void add(int v); q.push_back(v); endfunction
            function void setn(string s); name = s; endfunction
        endclass
        class D extends C;
            function int dget(); return i; endfunction
        endclass
        module m;
            C c1 = new, c2 = new;
            D d = new;
            initial begin
                c1.set(7);
                $display("%0d %0d %0d %0d %0d", c1.i, c1.get(), c2.get(), C::i, d.dget());
                c1.i = 3;
                $display("%0d %0d %0d %0d %0d", c1.i, c1.get(), c2.get(), C::i, d.dget());
                C::i = 10;
                c1.bump();
                c2.bump();
                $display("%0d %0d %0d %0d %0d", c1.i, c1.get(), c2.get(), C::i, d.dget());
                c1.add(1);
                c2.add(2);
                c1.setn("shared");
                $display("%0d %0d %s %s", c1.q.size(), C::q.size(), c2.name, C::name);
            end
        endmodule
    )") == "7 7 7 7 7\n"
           "3 3 3 3 3\n"
           "12 12 12 12 12\n"
           "2 2 shared shared\n");
}

// The same for a package class, reached through its scope, an import and a handle.
TEST_CASE("static property of a package class is one slot for methods, obj.p and P::C::p") {
    CHECK(run_capture(R"(
        package P;
            class C;
                static int j;
                function void set(int v); j = v; endfunction
                function int get(); return j; endfunction
            endclass
        endpackage
        module m;
            import P::*;
            C c = new;
            initial begin
                c.set(8);
                $display("%0d %0d %0d", c.j, c.get(), P::C::j);
                P::C::j = 4;
                $display("%0d %0d %0d", c.j, c.get(), P::C::j);
            end
        endmodule
    )") == "8 8 8\n"
           "4 4 4\n");
}

// Each specialization of a parameterized `$unit` class keeps its own slot, and
// that slot is still the one its methods use.
TEST_CASE("static property of a parameterized $unit class: one slot per specialization") {
    CHECK(run_capture(R"(
        class G #(int N = 1);
            static int k;
            function void set(int v); k = v + N; endfunction
            function int get(); return k; endfunction
        endclass
        module m;
            G#(1) a = new;
            G#(2) b = new;
            initial begin
                a.set(10);
                b.set(20);
                $display("%0d %0d %0d %0d", a.k, a.get(), b.k, b.get());
                G#(1)::k = 5;
                $display("%0d %0d %0d %0d", a.k, a.get(), b.k, b.get());
            end
        endmodule
    )") == "11 11 22 22\n"
           "5 5 22 22\n");
}

// Two top-level modules see the one slot as well: each top's accesses used to
// resolve against that top's own copy.
TEST_CASE("static property of a $unit class is shared by every top") {
    CHECK(run_capture(R"(
        class C;
            static int i;
            function void set(int v); i = v; endfunction
            function int get(); return i; endfunction
        endclass
        module top1;
            C c = new;
            initial begin
                c.set(8);
                #2 $display("top1 %0d %0d", c.i, c.get());
            end
        endmodule
        module top2;
            C c = new;
            initial #1 $display("top2 %0d %0d", c.i, c.get());
        endmodule
    )") == "top2 8 8\n"
           "top1 8 8\n");
}

// The other direction. A `$unit` or package generic specialized with a class a
// module declares (`Factory#(Packet)`) depends on that module, so it and the
// class's statics and methods are the module's, however the class is reached: a
// static property is one slot (LRM 8.9) and a function-static local one variable
// (6.21) per class, not one per Lowerer that happened to lower a copy. The
// constructor reached through the generic used to be built twice, once on the
// package side and once in the module, each with its own `n` and its own `count`.
TEST_CASE("a generic specialized with a module's class shares that class's statics") {
    CHECK(run_capture(R"(
        class Factory #(type T = int);
            static function T create();
                T obj = new;
                return obj;
            endfunction
        endclass
        module tb;
            class Packet;
                static int count;
                int id;
                function new(); static int n = 0; n++; count++; id = n; endfunction
            endclass
            Packet p1, p2, p3;
            initial begin
                p1 = Factory#(Packet)::create();
                p2 = new;
                p3 = Factory#(Packet)::create();
                $display("ids %0d %0d %0d count=%0d", p1.id, p2.id, p3.id, Packet::count);
            end
        endmodule
    )") == "ids 1 2 3 count=3\n");
}

// The generic reaches the module's property by handle and by scope, and writes it
// too; a module variable the module's class method updates is the module's, so
// that reaches it through the generic as well (it used to be refused as an unknown
// signal).
TEST_CASE("a package generic reads and writes a module class's static property and variables") {
    CHECK(run_capture(R"(
        class G #(type T = int);
            static function void bump_h(T h); h.cnt = h.cnt + 1; endfunction
            static function void bump_s(); T::cnt = T::cnt + 10; endfunction
            static function int peek(); return T::cnt; endfunction
            static function void go(T h); h.run(); endfunction
        endclass
        module m;
            int hits;
            class L;
                static int cnt;
                function void run(); hits++; endfunction
            endclass
            L l;
            initial begin
                l = new;
                G#(L)::bump_h(l);
                G#(L)::bump_s();
                $display("%0d %0d %0d", L::cnt, l.cnt, G#(L)::peek());
                L::cnt = 100;
                $display("%0d", G#(L)::peek());
                G#(L)::go(l);
                l.run();
                $display("hits=%0d", hits);
            end
        endmodule
    )") == "11 11 11\n"
           "100\n"
           "hits=2\n");
}

// Each specialization is its own class, so each has its own statics, and one
// named with a module's class, enum or a mix of those and a global class is
// initialized once, at the start of the simulation, by the module that owns it.
// A module-local class that extends a global one still shares the base's static.
TEST_CASE("a generic specialized with a module's types initializes and counts per specialization") {
    CHECK(run_capture(R"(
        class GBase; static int gcount; function new(); gcount++; endfunction endclass
        class GCls; static int gc; function new(); gc++; endfunction endclass
        class Reg #(type T = int);
            static int hits = 3;
            static function void touch(); hits++; endfunction
        endclass
        class Pair #(type A = int, type B = int);
            static int n;
            static function int bump(); n++; return n; endfunction
        endclass
        class Wrap #(type F = int);
            static function F make(); F f = new; return f; endfunction
        endclass
        class Factory #(type T = int);
            static function T create(); T o = new; return o; endfunction
        endclass
        module tb;
            typedef enum { RED, GREEN } color_t;
            class LocalDerived extends GBase; endclass
            class Packet; static int count; function new(); count++; endfunction endclass
            initial begin
                LocalDerived d;
                Packet p;
                d = Factory#(LocalDerived)::create();
                d = Factory#(LocalDerived)::create();
                p = Wrap#(Packet)::make();
                p = Wrap#(Packet)::make();
                Reg#(color_t)::touch();
                Reg#(color_t)::touch();
                Reg#(int)::touch();
                void'(Pair#(GCls, Packet)::bump());
                void'(Pair#(GCls, Packet)::bump());
                void'(Pair#(GCls, int)::bump());
                $display("gcount=%0d count=%0d color=%0d int=%0d pair=%0d %0d", GBase::gcount, Packet::count,
                         Reg#(color_t)::hits, Reg#(int)::hits, Pair#(GCls, Packet)::n, Pair#(GCls, int)::n);
            end
        endmodule
    )") == "gcount=2 count=2 color=5 int=4 pair=2 1\n");
}

// A static property initializer of a specialization named only by a module's own
// typedef still runs at the start of the simulation, before anything reads it.
TEST_CASE("a specialization with a module's class has its static initializer run") {
    CHECK(run_capture(R"(
        class Reg #(type T = int);
            static int cnt = 5;
            static int made;
            static function void note(); made++; endfunction
        endclass
        module tb;
            class L; endclass
            typedef Reg#(L) R;
            initial begin
                R::note(); R::note();
                $display("cnt=%0d made=%0d", R::cnt, R::made);
            end
        endmodule
    )") == "cnt=5 made=2\n");
}

// Two modules each declare a `Packet`: two classes, so two specializations of the
// one generic, and nothing is shared between them.
TEST_CASE("each module's class gets its own specialization of a global generic") {
    CHECK(run_capture(R"(
        class Factory #(type T = int);
            static int made;
            static function T create();
                T o = new; made++; return o;
            endfunction
        endclass
        module top1;
            class Packet; static int count; function new(); count++; endfunction endclass
            Packet p;
            initial begin
                p = Factory#(Packet)::create();
                p = Factory#(Packet)::create();
                #1 $display("top1 count=%0d made=%0d", Packet::count, Factory#(Packet)::made);
            end
        endmodule
        module top2;
            class Packet; static int count; function new(); count++; endfunction endclass
            Packet p;
            initial begin
                p = Factory#(Packet)::create();
                #2 $display("top2 count=%0d made=%0d", Packet::count, Factory#(Packet)::made);
            end
        endmodule
    )") == "top1 count=2 made=2\n"
           "top2 count=1 made=1\n");
}

// A design names what one unit imports from another by a name relative to the unit,
// so everything a unit holds under a class's name has to have a name of its own: a
// specialization is one class (LRM 8.25), with statics of its own, as long as its
// arguments differ in any way. UVM's registry is the shape that did not: a class
// names `Reg#(this_type, S)` with the enclosing generic's own parameters, so slang
// prints `p::Comp::this_type` whichever specialization of `Comp` it is in, and the
// two statics, which a time-zero initializer and a module both reach from other
// units, shared one name (uvm_registry_common#(...)::m__initialized, one per
// registered class). Verilator 5.050 agrees.
TEST_CASE("specializations named by an enclosing generic's parameters have statics of their own") {
    CHECK(run_capture(R"(
        package p;
            class Reg #(type T = int, string S = "");
                static int hits = 10;
                static function int touch(); hits++; return hits; endfunction
            endclass
            class Comp #(type T = int, string S = "<unknown>");
                typedef Comp#(T, S) this_type;
                static function int go(); return Reg#(this_type, S)::touch(); endfunction
            endclass
            class D; endclass
            class E; endclass
        endpackage
        module top;
            import p::*;
            initial begin
                $display("%0d %0d %0d", Comp#(D)::go(), Comp#(E)::go(), Comp#(D)::go());
                $display("%0d %0d", Reg#(Comp#(D)::this_type, "<unknown>")::hits,
                         Reg#(Comp#(E)::this_type, "<unknown>")::hits);
            end
        endmodule
    )") == "11 11 12\n"
           "12 11\n");
}

// slang prints a class argument by its name alone, so `R#(q1::D)` and `R#(q2::D)`
// printed alike. They are two classes, so two specializations (LRM 8.25). Verilator
// 5.050 runs them as one (it prints `2 3 4`), which the LRM does not allow.
TEST_CASE("classes of one name in two packages are different arguments") {
    CHECK(run_capture(R"(
        package q1; class D; endclass endpackage
        package q2; class D; endclass endpackage
        package p;
            class R #(type T = int);
                static int n = 1;
                static function int bump(); n++; return n; endfunction
            endclass
        endpackage
        module top;
            initial $display("%0d %0d %0d", p::R#(q1::D)::bump(), p::R#(q2::D)::bump(), p::R#(q1::D)::bump());
        endmodule
    )") == "2 2 3\n");
}

// slang names a nested class by its own name, so the `N` of `A` and the `N` of `B`
// were one name, and so were the `In` of every specialization of `G`.
TEST_CASE("classes nested in two classes, or in two specializations of one, have statics of their own") {
    CHECK(run_capture(R"(
        package p;
            class A; class N; static int x = 1; endclass endclass
            class B; class N; static int x = 2; endclass endclass
            class G #(int V = 1);
                class In; static int y = V; endclass
                static function int get(); return In::y; endfunction
            endclass
        endpackage
        module top;
            initial $display("%0d %0d %0d %0d", p::A::N::x, p::B::N::x, p::G#(1)::get(), p::G#(2)::get());
        endmodule
    )") == "1 2 1 2\n");
}

// A static local is named by its subroutine, so two subroutines of one name in a
// unit named their statics alike: methods of two classes, two specializations of one
// (each has its own copies, LRM 8.25), and a package's or a module's own function
// beside them. Verilator 5.050 agrees.
TEST_CASE("a static local of a method belongs to its class and specialization") {
    CHECK(run_capture(R"(
        package p;
            class G #(type T = int);
                static function int f(); static int n = 10; n++; return n; endfunction
            endclass
            class H;
                static function int f(); static int n = 20; n++; return n; endfunction
            endclass
            function int f(); static int n = 30; n++; return n; endfunction
        endpackage
        module top;
            function int f(); static int n = 40; n++; return n; endfunction
            class L;
                static function int f(); static int n = 50; n++; return n; endfunction
            endclass
            initial $display("%0d %0d %0d %0d %0d %0d %0d %0d", p::G#(int)::f(), p::G#(bit)::f(), p::H::f(), p::f(),
                             f(), L::f(), p::G#(int)::f(), L::f());
        endmodule
    )") == "11 11 21 31 41 51 12 52\n");
}

// Specialized with the module's own class, a package generic keeps its statics in
// the module, and its method bodies, which the package holds, reach them by name
// from there. Two generics with a method of one name are two sets of statics in
// one unit. Verilator 5.050 agrees.
TEST_CASE("package generics specialized with a module's class keep their method statics apart") {
    CHECK(run_capture(R"(
        package p;
            class Factory #(type T = int);
                static function int make(); static int n = 100; n++; return n; endfunction
            endclass
            class Maker #(type T = int);
                static function int make(); static int n = 200; n++; return n; endfunction
            endclass
            function int make(); static int n = 300; n++; return n; endfunction
        endpackage
        module tb;
            class Packet; endclass
            initial $display("%0d %0d %0d %0d %0d", p::Factory#(Packet)::make(), p::Maker#(Packet)::make(),
                             p::Factory#(Packet)::make(), p::Maker#(Packet)::make(), p::make());
        endmodule
    )") == "101 201 102 202 301\n");
}

// A static local of a class method is reachable by hierarchical name from a
// sibling method (LRM 6.21: "It is permissible to hierarchically reference any
// static variable unless the variable is declared inside an unnamed block. This
// includes static variables declared inside automatic tasks and functions."; 13.4.1),
// whichever method is lowered first, and its initializer runs once before any
// process (6.8), even when the declaring method is never called. One copy per
// class, shared by every object and derived class (6.21, 8.13), one per
// specialization (8.25). Expected values: oracle for issue #73, group "class".
TEST_CASE("a static local of a method is reached by name from a sibling method") {
    CHECK(run_capture(R"(
        class C;
          function int rd_before(); return visit.cr; endfunction
          function void wr_before(int v); visit.cr = v; endfunction
          function void visit();
            static int cr = 10;
            cr++;
          endfunction
          function int rd_after(); return visit.cr; endfunction
          function void wr_after(int v); visit.cr = v; endfunction
        endclass
        module t;
          C c1, c2;
          initial begin
            c1 = new; c2 = new;
            $display("init %0d %0d", c1.rd_before(), c1.rd_after());
            c1.visit(); c2.visit();
            $display("two calls %0d %0d %0d", c1.rd_before(), c1.rd_after(), c2.rd_after());
            c1.wr_before(20);
            $display("wr_before %0d %0d", c1.rd_after(), c2.rd_before());
            c2.visit();
            $display("visit %0d", c1.rd_before());
            c2.wr_after(30);
            $display("wr_after %0d %0d", c1.rd_before(), c1.rd_after());
          end
        endmodule
    )") == "init 10 10\n"
           "two calls 12 12 12\n"
           "wr_before 20 20\n"
           "visit 21\n"
           "wr_after 30 30\n");
}

TEST_CASE("a static local of a never-called method holds its initializer") {
    CHECK(run_capture(R"(
        class N;
          function int rd_before(); return decl.cr; endfunction
          function string rd_s_before(); return decl.s; endfunction
          function void decl();
            static int cr = 7;
            static string s = "init";
            cr++; s = "called";
          endfunction
          function int rd_after(); return decl.cr; endfunction
          function void wr_after(int v); decl.cr = v; endfunction
        endclass
        module t;
          N n;
          initial begin
            n = new;
            $display("t=%0d %0d %0d %s", $time, n.rd_before(), n.rd_after(), n.rd_s_before());
            n.wr_after(9);
            $display("t=%0d %0d %0d", $time, n.rd_before(), n.rd_after());
          end
        endmodule
    )") == "t=0 7 7 init\n"
           "t=0 9 9\n");
}

TEST_CASE("a static local of a static method is reached by name from a sibling") {
    CHECK(run_capture(R"(
        class S;
          static function int rd_before(); return bump.n; endfunction
          static function void bump();
            static int n = 3;
            n += 2;
          endfunction
          static function int rd_after(); return bump.n; endfunction
          static function void set_after(int v); bump.n = v; endfunction
        endclass
        module t;
          initial begin
            $display("init %0d %0d", S::rd_before(), S::rd_after());
            S::bump();
            $display("bump %0d %0d", S::rd_before(), S::rd_after());
            S::set_after(40);
            S::bump();
            $display("set+bump %0d", S::rd_before());
          end
        endmodule
    )") == "init 3 3\n"
           "bump 5 5\n"
           "set+bump 42\n");
}

TEST_CASE("each specialization has its own copy of a method's static local") {
    CHECK(run_capture(R"(
        class P #(int W = 1);
          function int rd(); return visit.cr; endfunction
          function void wr(int v); visit.cr = v; endfunction
          function void visit();
            static int cr = W * 100;
            cr++;
          endfunction
        endclass
        module t;
          P#(1) a, a2;
          P#(2) b;
          initial begin
            a = new; a2 = new; b = new;
            $display("init a=%0d b=%0d", a.rd(), b.rd());
            a.visit(); a.visit(); b.visit();
            $display("visit a=%0d a2=%0d b=%0d", a.rd(), a2.rd(), b.rd());
            b.wr(7);
            $display("wr b a=%0d b=%0d", a.rd(), b.rd());
            a2.wr(55);
            $display("wr a2 a=%0d b=%0d", a.rd(), b.rd());
          end
        endmodule
    )") == "init a=100 b=200\n"
           "visit a=102 a2=102 b=201\n"
           "wr b a=102 b=7\n"
           "wr a2 a=55 b=7\n");
}

TEST_CASE("derived classes reach the static local of an inherited method") {
    CHECK(run_capture(R"(
        class B;
          function int rd_b_before(); return visit.cr; endfunction
          function void visit();
            static int cr = 1;
            cr += 10;
          endfunction
          function int rd_b_after(); return visit.cr; endfunction
        endclass
        class D1 extends B;
          function int rd_d(); return visit.cr; endfunction
          function void wr_d(int v); visit.cr = v; endfunction
        endclass
        class D2 extends B;
          function int rd_d(); return visit.cr; endfunction
        endclass
        module t;
          B b; D1 d1; D2 d2;
          initial begin
            b = new; d1 = new; d2 = new;
            $display("init %0d %0d %0d %0d", b.rd_b_before(), b.rd_b_after(), d1.rd_d(), d2.rd_d());
            d1.visit();
            $display("d1.visit %0d %0d %0d %0d", b.rd_b_before(), b.rd_b_after(), d1.rd_d(), d2.rd_d());
            d1.wr_d(50);
            $display("d1.wr %0d %0d %0d %0d", b.rd_b_before(), b.rd_b_after(), d1.rd_d(), d2.rd_d());
            d2.visit();
            $display("d2.visit %0d %0d %0d %0d", b.rd_b_before(), b.rd_b_after(), d1.rd_d(), d2.rd_d());
          end
        endmodule
    )") == "init 1 1 1 1\n"
           "d1.visit 11 11 11 11\n"
           "d1.wr 50 50 50 50\n"
           "d2.visit 60 60 60 60\n");
}

// The same two programs with the classes declared in the module, which a top lowers
// itself rather than the pass that lowers `$unit` and package classes.
TEST_CASE("a module's class reaches its method statics by name") {
    CHECK(run_capture(R"(
        module t;
          class C;
            function int rd_before(); return visit.cr; endfunction
            function void wr_before(int v); visit.cr = v; endfunction
            function void visit();
              static int cr = 10;
              cr++;
            endfunction
            function int rd_after(); return visit.cr; endfunction
            function void wr_after(int v); visit.cr = v; endfunction
          endclass
          class N;
            function int rd_before(); return decl.cr; endfunction
            function string rd_s_before(); return decl.s; endfunction
            function void decl();
              static int cr = 7;
              static string s = "init";
              cr++; s = "called";
            endfunction
            function int rd_after(); return decl.cr; endfunction
            function void wr_after(int v); decl.cr = v; endfunction
          endclass
          C c1, c2;
          N n;
          initial begin
            c1 = new; c2 = new;
            $display("init %0d %0d", c1.rd_before(), c1.rd_after());
            c1.visit(); c2.visit();
            $display("two calls %0d %0d %0d", c1.rd_before(), c1.rd_after(), c2.rd_after());
            c1.wr_before(20);
            $display("wr_before %0d %0d", c1.rd_after(), c2.rd_before());
            c2.visit();
            $display("visit %0d", c1.rd_before());
            c2.wr_after(30);
            $display("wr_after %0d %0d", c1.rd_before(), c1.rd_after());
            n = new;
            $display("t=%0d %0d %0d %s", $time, n.rd_before(), n.rd_after(), n.rd_s_before());
            n.wr_after(9);
            $display("t=%0d %0d %0d", $time, n.rd_before(), n.rd_after());
          end
        endmodule
    )") == "init 10 10\n"
           "two calls 12 12 12\n"
           "wr_before 20 20\n"
           "visit 21\n"
           "wr_after 30 30\n"
           "t=0 7 7 init\n"
           "t=0 9 9\n");
}

// UVM 1.2's uvm_component_name_check_visitor: a package class's virtual `end_v`
// reads `visit.compiled_regex`, an uninitialized static of the sibling virtual
// `visit`, both overriding a parameterized base. `end_v` lowered as a run-time fatal
// stub. Values as in the sibling-method case above.
TEST_CASE("a virtual method reads a sibling's static local in a package class") {
    CHECK(run_capture(R"(
        package p;
          virtual class visitor #(type NODE = int);
            virtual function void begin_v(); endfunction
            virtual function void end_v(); endfunction
            pure virtual function void visit(NODE node);
          endclass
          class name_check extends visitor #(int);
            virtual function void end_v(); $display("end %0d", visit.compiled); endfunction
            virtual function void visit(int node);
              static int compiled;
              if (compiled == 0) compiled = node;
            endfunction
          endclass
        endpackage
        module t;
          p::visitor #(int) v;
          p::name_check c;
          initial begin
            c = new;
            v = c;
            v.begin_v(); v.end_v(); v.visit(5); v.visit(6); v.end_v();
          end
        endmodule
    )") == "end 0\n"
           "end 5\n");
}

// Two blocks of one method each declaring a static of one name are two variables
// (LRM 23.6: named blocks within functions create new branches; 6.21). They shared
// one storage name, which aborted lowering, whether or not the method was called.
TEST_CASE("statics of one name in two blocks of a method are separate") {
    CHECK(run_capture(R"(
        class C;
          function void visit(); begin : b1 static int q = 4; end begin : b2 static int q = 7; end endfunction
        endclass
        module t; C c; initial begin c = new; $display("f1 ok"); end endmodule
    )") == "f1 ok\n");
    CHECK(run_capture(R"(
        class C;
          function void visit(); begin static int q = 4; end begin static int q = 7; end endfunction
        endclass
        module t; C c; initial begin c = new; $display("f2 ok"); end endmodule
    )") == "f2 ok\n");
    CHECK(run_capture(R"(
        class C;
          function void visit();
            begin : b1 static int q = 4; $display("b1 %0d", q); end
            begin : b2 static int q = 7; $display("b2 %0d", q); end
          endfunction
        endclass
        module t; C c; initial begin c = new; c.visit(); end endmodule
    )") == "b1 4\nb2 7\n");
}

// A static in a named block of a method is reached as `visit.b1.q` (LRM 23.6: named
// blocks within functions create new branches); one in an unnamed block cannot be
// named (6.21) but is still its own variable. Expected values: oracle for issue #73,
// c06 and c07.
TEST_CASE("statics in named blocks of a method are reached through the block") {
    CHECK(run_capture(R"(
        class A;
          function int rd1_before(); return visit.b1.q; endfunction
          function int rd2_before(); return visit.b2.q; endfunction
          function void visit();
            begin : b1
              static int q = 11;
              q++;
            end
            begin : b2
              static int q = 22;
              q += 2;
            end
          endfunction
          function int rd1_after(); return visit.b1.q; endfunction
          function int rd2_after(); return visit.b2.q; endfunction
          function void wr1_after(int v); visit.b1.q = v; endfunction
          function void wr2_after(int v); visit.b2.q = v; endfunction
        endclass
        class B;
          function int rd1_before(); return visit.b1.q; endfunction
          function int rd2_before(); return visit.b2.q; endfunction
          function void wr2_before(int v); visit.b2.q = v; endfunction
          function void visit();
            begin : b1
              static int q = 11;
              q++;
            end
            begin : b2
              static int q = 22;
              q += 2;
            end
          endfunction
          function int rd1_after(); return visit.b1.q; endfunction
          function int rd2_after(); return visit.b2.q; endfunction
          function void wr1_after(int v); visit.b1.q = v; endfunction
        endclass
        module t;
          A a; B b;
          initial begin
            a = new; b = new;
            $display("A init %0d %0d %0d %0d", a.rd1_before(), a.rd1_after(), a.rd2_before(), a.rd2_after());
            a.wr1_after(5);
            $display("A wr1 %0d %0d", a.rd1_before(), a.rd2_after());
            a.wr2_after(6);
            $display("A wr2 %0d %0d", a.rd1_after(), a.rd2_before());
            $display("B init %0d %0d %0d %0d", b.rd1_before(), b.rd1_after(), b.rd2_before(), b.rd2_after());
            b.visit();
            $display("B v1 %0d %0d %0d %0d", b.rd1_before(), b.rd1_after(), b.rd2_before(), b.rd2_after());
            b.visit();
            $display("B v2 %0d %0d %0d %0d", b.rd1_before(), b.rd1_after(), b.rd2_before(), b.rd2_after());
            b.wr1_after(100); b.wr2_before(50);
            $display("B wr %0d %0d", b.rd1_before(), b.rd2_after());
            b.visit();
            $display("B v3 %0d %0d", b.rd1_after(), b.rd2_before());
          end
        endmodule
    )") == "A init 11 11 22 22\n"
           "A wr1 5 22\n"
           "A wr2 5 6\n"
           "B init 11 11 22 22\n"
           "B v1 12 12 24 24\n"
           "B v2 13 13 26 26\n"
           "B wr 100 50\n"
           "B v3 101 52\n");
}

TEST_CASE("statics in unnamed blocks of a method are separate variables") {
    CHECK(run_capture(R"(
        class U;
          int r1, r2;
          function void visit();
            begin
              static int q = 1;
              q++;
              r1 = q;
            end
            begin
              static int q = 100;
              q += 10;
              r2 = q;
            end
          endfunction
        endclass
        class Z;
          function void visit();
            begin
              static int q = 1;
              q++;
            end
            begin
              static int q = 100;
              q += 10;
            end
          endfunction
        endclass
        module t;
          U u1, u2;
          Z z;
          initial begin
            u1 = new; u2 = new; z = new;
            u1.visit();
            $display("v1 %0d %0d", u1.r1, u1.r2);
            u1.visit();
            $display("v2 %0d %0d", u1.r1, u1.r2);
            u2.visit();
            $display("u2 %0d %0d", u2.r1, u2.r2);
            $display("z created");
          end
        endmodule
    )") == "v1 2 110\n"
           "v2 3 120\n"
           "u2 4 130\n"
           "z created\n");
}

// %m inside a package class method called from a module is the method's own path.
TEST_CASE("%m in a package class method called from a module is the method's path") {
    CHECK(run_capture(R"(
        package p;
            class C; function void who(); $display("%m"); endfunction endclass
        endpackage
        module top;
            import p::*;
            C c = new;
            initial c.who();
        endmodule
    )") == "p.C.who\n");
}
