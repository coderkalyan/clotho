#include <doctest/doctest.h>

#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "Subprocess.h"
#include "ir/Module.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/symbols/CompilationUnitSymbols.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/SyntaxTree.h"

using namespace clotho;
using test::run_capture;

namespace {

std::string fails(std::string_view source) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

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

// -- Single inheritance (LRM 8.13), Phase 2 --
// Prefix layout: base properties are laid first, so an inherited property keeps
// its base-relative field index and an upcast is the same pointer. Non-virtual
// methods bind statically. super.new / super.method run against the same object.
// iverilog's class support cannot resolve inherited methods from a derived
// method body.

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

// -- Eager static property initialization (LRM 6.21 / 8.9) --
// LRM 6.21: the explicit `static` keyword marks "the user's intent of executing
// that initialization only once at the beginning of simulation"; LRM 8.9 lets a
// static property be used "without creating an object of that type". Together:
// the initializer runs at time zero whether or not anything ever reads the
// property or constructs the class. Every expectation below is Verilator 5.050's
// (iverilog cannot parse the package form).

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

// A static's initializer runs after the module variables and the statics it reads
// (LRM 6.8, 8.9), whether or not the class has a virtual method or a randomize() hook,
// and a variable initializer declared later sees it.
TEST_CASE("class static property: initialized after what its initializer reads") {
    SUBCASE("a module variable, in a class with a virtual method") {
        CHECK(run_capture(R"(
            module m;
                int g = 5;
                class C; static int s = g; virtual function int get(); return s; endfunction endclass
                C c = new;
                initial $display("s=%0d", c.get());
            endmodule
        )") == "s=5\n");
    }
    SUBCASE("an earlier static of the same class") {
        CHECK(run_capture(R"(
            module m;
                class C;
                    static C inst = new;
                    static int id = inst.seed + 1;
                    int seed = 41;
                    virtual function int get(); return id; endfunction
                endclass
                initial $display("id=%0d", C::inst.get());
            endmodule
        )") == "id=42\n");
    }
    SUBCASE("another class's static, in a class with a randomize hook") {
        CHECK(run_capture(R"(
            module m;
                class Cfg; static int limit = 100; static function int get(); return limit; endfunction endclass
                class Pkt;
                    static int max = Cfg::get();
                    rand bit [7:0] x;
                    int seen;
                    function void pre_randomize(); seen = max; endfunction
                endclass
                function automatic int first();
                    Pkt p;
                    int lim;
                    lim = Cfg::get();
                    p = new;
                    void'(p.randomize());
                    return p.seen;
                endfunction
                int v = first();
                initial $display("v=%0d max=%0d", v, Pkt::max);
            endmodule
        )") == "v=100 max=100\n");
    }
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

// An aggregate that owns heap (a string member) now returns by value like any
// other: the return ABI's copy is per-leaf (BodyEmitter::assign_value) instead of a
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

// A parameter read through the handle a function returns still makes the call, once for each
// read (LRM 11.3.5): the value is a constant, but the call is not optional. The select form
// runs the call too.
TEST_CASE("a class parameter read through a function result still calls the function (LRM 11.3.5)") {
    const std::string out = run_capture(R"(
        module top;
            class C;
                localparam int P = 6;
                localparam logic [3:0] B = 4'b0110;
            endclass
            int calls;
            function automatic C pick();
                C c = new;
                calls++;
                return c;
            endfunction
            int x, y;
            initial begin
                x = pick().P;
                $display("%0d, calls %0d", x, calls);
                y = pick().B[1];
                $display("%0d, calls %0d", y, calls);
                x = pick().P + pick().B[2];
                $display("%0d, calls %0d", x, calls);
            end
        endmodule
    )");
    CHECK(out == "6, calls 1\n1, calls 2\n7, calls 4\n");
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

// `super.c` in a method of B names A's block, which B does not replace: legal on a B object. On a C object, which
// replaces c below B, the object has no such block, so the call stops the run (LRM 8.15, 8.23, 18.5.2). Plain `c`
// is the object's own block and stays legal.
TEST_CASE("constraint_mode through super stops the run when a subclass of the method's class replaces the block") {
    constexpr std::string_view src = "module m;\n"
                                     "    class A; rand int x; constraint c { x == 1; } endclass\n"
                                     "    class B extends A;\n"
                                     "        function void f(); super.c.constraint_mode(0); endfunction\n"
                                     "        function int q(); return super.c.constraint_mode(); endfunction\n"
                                     "        function void h(); c.constraint_mode(0); endfunction\n"
                                     "    endclass\n"
                                     "    class C extends B; constraint c { x == 2; } endclass\n"
                                     "    B b; C o;\n"
                                     "    initial begin\n"
                                     "        b = new; b.f(); $display(\"B %0d\", b.q());\n"
                                     "        o = new; o.h(); $display(\"C %0d\", o.c.constraint_mode());\n"
                                     "        o.f();\n"
                                     "        $display(\"unreached\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "B 0\nC 0\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("FATAL: ") != std::string::npos);
    CHECK(run.err.find("constraint_mode() through super or a class scope names a constraint that the object's class "
                       "replaces") != std::string::npos);
}

// The same run-time stop in a property initializer: each new object runs it, so a C stops at `new`.
TEST_CASE("constraint_mode through super in a property initializer stops the run for a replacing subclass") {
    constexpr std::string_view src = "module m;\n"
                                     "    class A; rand int x; constraint c { x == 1; } endclass\n"
                                     "    class B extends A; int m = super.c.constraint_mode(); endclass\n"
                                     "    class C extends B; constraint c { x == 2; } endclass\n"
                                     "    B b; C o;\n"
                                     "    initial begin\n"
                                     "        b = new; $display(\"B %0d\", b.m);\n"
                                     "        o = new;\n"
                                     "        $display(\"unreached\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "B 1\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("FATAL: ") != std::string::npos);
}

// The same run-time stop in a default argument: the argument is evaluated in the call on the replacing object.
TEST_CASE("constraint_mode through super in a default argument stops the run for a replacing subclass") {
    constexpr std::string_view src =
      "module m;\n"
      "    class A; rand int x; constraint c { x == 1; } endclass\n"
      "    class B extends A;\n"
      "        function int g(int a = super.c.constraint_mode()); return a; endfunction\n"
      "    endclass\n"
      "    class C extends B; constraint c { x == 2; } endclass\n"
      "    B b; C o;\n"
      "    initial begin\n"
      "        b = new; $display(\"B %0d\", b.g());\n"
      "        o = new;\n"
      "        $display(\"C %0d\", o.g());\n"
      "        $display(\"unreached\");\n"
      "    end\n"
      "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "B 1\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("FATAL: ") != std::string::npos);
}

// The same run-time stop in a parameterized class: a specialization's initializer is lowered for each subclass.
TEST_CASE("constraint_mode through super in a parameterized class stops the run for a replacing subclass") {
    constexpr std::string_view src = "module m;\n"
                                     "    class A; rand int x; constraint c { x == 1; } endclass\n"
                                     "    class P #(int K = 1) extends A; int m = super.c.constraint_mode(); endclass\n"
                                     "    class Q extends P #(1); constraint c { x == 2; } endclass\n"
                                     "    P #(1) p; Q q;\n"
                                     "    initial begin\n"
                                     "        p = new; $display(\"P %0d\", p.m);\n"
                                     "        q = new;\n"
                                     "        $display(\"unreached\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "P 1\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("FATAL: ") != std::string::npos);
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

// -- Runtime type identity and `$cast` (LRM 6.24.2 / 8.16) --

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
    const LowerResult          r   = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    check_every_class_desc_complete(*r.module);
}

// -- Interface classes (LRM 8.26) --
//
// Oracle situation, measured on this workstation:
// iverilog 13 cannot parse an `interface class` at all ("syntax error" on the
// declaration), so it is no oracle here. Verilator 5.050 implements a large subset
// and every expectation below that it can run was cross-checked against it; the two
// it gets WRONG against explicit LRM text are marked LRM-pinned at their case, so a
// later Verilator release cannot silently reclassify them.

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

// A class method built only for a static initializer may compile to a run-time fatal
// stub. Only a gap or an opt-in can wait for the run: illegal code is an error.
TEST_CASE("class: illegal code in a method that would be stubbed is still an error") {
    const LowerResult r = lower_text("package p;\n"
                                     "  class c;\n"
                                     "    static function int f(); string s; return !s; endfunction\n"
                                     "    static int x = f();\n"
                                     "  endclass\n"
                                     "endpackage\n"
                                     "module m; initial $finish; endmodule");
    clotho::test::check_error(r, ErrorReason::Illegal, "logical negation of a string");
}

// The stub reports the refusal when it runs, and the refusal here names specifiers.
TEST_CASE("class: a stub's run-time report holds the refusal's text whole") {
    const auto run = clotho::test::run_design_captured("package p;\n"
                                                       "  class c;\n"
                                                       "    static function int f(); real r; "
                                                       "return $sscanf(\"1\", \"%t\", r); endfunction\n"
                                                       "    static int x = f();\n"
                                                       "  endclass\n"
                                                       "endpackage\n"
                                                       "module m; initial $display(p::c::x); endmodule\n");
    CHECK(clotho::test::design_exit_code(run) == 1);
    CHECK_MESSAGE(run.err.find("%t") != std::string::npos, run.err);
    CHECK_MESSAGE(run.err.find("[E0293]") != std::string::npos, run.err);
}

// LRM 6.21: an element of a queue or dynamic array is no target, in an object too.
TEST_CASE("class: a nonblocking assignment to an element of a dynamic property is illegal") {
    for (const std::string_view target : { "o.d[0]", "o.q[0]" }) {
        const LowerResult r = lower_text("module m; class C; int d[]; int q[$]; endclass\n"
                                         "task automatic t(C o); " +
                                         std::string(target) + " <= 1; endtask\nendmodule\n");
        clotho::test::check_error(r, ErrorReason::Illegal, "dynamically sized arrays");
    }
}

// The target of a nonblocking assignment through a handle is in the object, which is
// neither automatic nor dynamically sized (LRM 6.21), so refusing one is a gap, and
// one a method that is never called can carry.
TEST_CASE("class: a nonblocking assignment to part of a property is unsupported, not illegal") {
    for (const std::string_view target : { "o.a[1]", "o.s.f", "o.a[1][0]" }) {
        const LowerResult r = lower_text(R"(
            package p;
              typedef struct { int f; } S;
              class C;
                int a[2];
                S s;
                static function int f(C o); )" +
                                         std::string(target) + R"( <= 1; return 1; endfunction
                static int x = f(null);
              endclass
            endpackage
            module m; initial $finish; endmodule
        )");
        CHECK_MESSAGE(r.ok, r.diagnostic_text());
        CHECK(clotho::test::reports_unsupported(r));
    }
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

// LRM 8.20, 8.26: an interface class override may return a derived class or an
// extending interface class, not an unrelated class or a class that only implements
// the interface return type (LRM_NOTES note 158).
TEST_CASE("interface class: covariant return accepts derived class and extending interface") {
    CHECK(run_capture(R"(
        class Base;
          virtual function string id(); return "Base"; endfunction
        endclass
        class Derived extends Base;
          int extra = 7;
          virtual function string id(); return "Derived"; endfunction
        endclass
        interface class MakeBase; pure virtual function Base make(); endclass
        interface class MakeDerived; pure virtual function Derived make(); endclass
        interface class I; pure virtual function I me(); endclass
        interface class J extends I; pure virtual function string name(); endclass
        class Maker implements MakeDerived, MakeBase, J;
          virtual function Derived make(); make = new; endfunction
          virtual function J me(); return this; endfunction
          virtual function string name(); return "Maker"; endfunction
        endclass
        module m;
          Maker mk;
          MakeBase mb;
          MakeDerived md;
          I i;
          J j;
          initial begin
            mk = new;
            mb = mk;
            md = mk;
            i = mk;
            j = mk.me();
            $display("%s %s %0d %0d %s", mb.make().id(), md.make().id(), md.make().extra,
                     i.me() == i, j.name());
          end
        endmodule
    )") == "Derived Derived 7 1 Maker\n");

    // Unrelated return type stays illegal.
    const LowerResult unrelated = lower_text(R"(
        class Base; endclass
        class Other; endclass
        interface class MakeBase; pure virtual function Base make(); endclass
        class Bad implements MakeBase;
          virtual function Other make(); return null; endfunction
        endclass
        module m; endmodule
    )");
    clotho::test::check_error(unrelated, ErrorReason::Illegal, "return type");

    // A class that only implements the interface return type stays illegal (note 158).
    const LowerResult impl_only = lower_text(R"(
        interface class I; pure virtual function I me(); endclass
        class B implements I;
          virtual function B me(); return this; endfunction
        endclass
        module m; endmodule
    )");
    clotho::test::check_error(impl_only, ErrorReason::Illegal, "return type");

    // Returning a base class where a derived class is declared stays illegal.
    const LowerResult wider = lower_text(R"(
        class Base; endclass
        class Derived extends Base; endclass
        interface class MakeDerived; pure virtual function Derived make(); endclass
        class Bad implements MakeDerived;
          virtual function Base make(); return null; endfunction
        endclass
        module m; endmodule
    )");
    clotho::test::check_error(wider, ErrorReason::Illegal, "return type");
}

// LRM 8.25.1: inside a nested class of a parameterized class C, C::p refers to
// the enclosing specialization, not the default. Outside C it stays an error, and
// C#() still denotes the default specialization.
TEST_CASE("class scope: unadorned C::p in a nested class uses the enclosing specialization") {
    CHECK(run_capture(R"(
        class C #(int p = 1);
          class Mid;
            class Inner;
              static function int get();
                return C::p;
              endfunction
              static function int get_default();
                return C#()::p;
              endfunction
            endclass
          endclass
          class InnerP #(int q = 2);
            static function int both();
              return C::p * 10 + InnerP::q;
            endfunction
          endclass
        endclass
        module m;
          initial $display("%0d %0d %0d",
                           C#(7)::Mid::Inner::get(),
                           C#(7)::Mid::Inner::get_default(),
                           C#(7)::InnerP#(5)::both());
        endmodule
    )") == "7 1 75\n");

    const LowerResult outside = lower_text(R"(
        class C #(int p = 1); endclass
        module m;
          initial $display("%0d", C::p);
        endmodule
    )");
    clotho::test::check_error(outside, ErrorReason::Illegal, "generic class with '::'");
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
// handle that was 8 mod 16. clamp_unproven_align (ir/Codegen.cpp) clamps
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
// both ends (BodyEmitter::assign_value), which codegen expands inline with the same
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

// A default argument evaluated for a bare call on the SAME object.
TEST_CASE("default argument of a bare same-object call") {
    constexpr std::string_view src = R"(
        module m;
            class A;
                int seed = 30;
                function int dflt();
                    return seed + 3;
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
                $display("%0d", a.self_call());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "33\n");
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

// A static local of a class method is reachable by hierarchical name from a
// sibling method (LRM 6.21: "It is permissible to hierarchically reference any
// static variable unless the variable is declared inside an unnamed block. This
// includes static variables declared inside automatic tasks and functions."; 13.4.1),
// whether the reader is lowered before or after the declaring method, and its
// initializer runs before any process (6.8) even when the method is never called.
// One copy per class, shared by every object; one per specialization (8.25). `N`
// is a module's class, whose statics the top's own pass declares. Expected values:
// oracle for issue #73, c01, c02, c04.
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
        endclass
        class P #(int W = 1);
          function int rd(); return visit.cr; endfunction
          function void visit();
            static int cr = W * 100;
            cr++;
          endfunction
        endclass
        module t;
          class N;
            function int rd_before(); return decl.cr; endfunction
            function string rd_s_before(); return decl.s; endfunction
            function void decl();
              static int cr = 7;
              static string s = "init";
              cr++;
              s = "called";
            endfunction
            function int rd_after(); return decl.cr; endfunction
          endclass
          C c1, c2;
          P#(1) a, a2;
          P#(2) b;
          N n;
          initial begin
            c1 = new;
            c2 = new;
            a = new;
            a2 = new;
            b = new;
            n = new;
            $display("init %0d %0d", c1.rd_before(), c1.rd_after());
            c1.visit();
            c2.visit();
            $display("two calls %0d %0d %0d", c1.rd_before(), c1.rd_after(), c2.rd_after());
            c1.wr_before(20);
            $display("wr_before %0d %0d", c1.rd_after(), c2.rd_before());
            $display("init a=%0d b=%0d", a.rd(), b.rd());
            a.visit();
            a.visit();
            b.visit();
            $display("visit a=%0d a2=%0d b=%0d", a.rd(), a2.rd(), b.rd());
            $display("t=%0d %0d %0d %s", $time, n.rd_before(), n.rd_after(), n.rd_s_before());
          end
        endmodule
    )") == "init 10 10\n"
           "two calls 12 12 12\n"
           "wr_before 20 20\n"
           "init a=100 b=200\n"
           "visit a=102 a2=102 b=201\n"
           "t=0 7 7 init\n");
}

// Statics of one name in two blocks of a method are two variables: reached as
// `visit.b1.q` through named blocks (23.6: "Named blocks within ... tasks and
// functions shall create new branches"), not nameable in unnamed ones (6.21). `A`
// and `Z` are never called; sharing one storage name aborted lowering for them.
// Expected values: oracle for issue #73, c06 and c07.
TEST_CASE("statics of one name in blocks of a method are separate variables") {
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
        endclass
        class B;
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
        endclass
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
          A a;
          B b;
          U u1;
          Z z;
          initial begin
            a = new;
            b = new;
            u1 = new;
            z = new;
            $display("A init %0d %0d %0d %0d", a.rd1_before(), a.rd1_after(), a.rd2_before(), a.rd2_after());
            b.visit();
            $display("B v1 %0d %0d %0d %0d", b.rd1_before(), b.rd1_after(), b.rd2_before(), b.rd2_after());
            u1.visit();
            $display("v1 %0d %0d", u1.r1, u1.r2);
            $display("z created");
          end
        endmodule
    )") == "A init 11 11 22 22\n"
           "B v1 12 12 24 24\n"
           "v1 2 110\n"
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
    )") == "p::C::who\n");
}

// LRM 8.7: after the base class constructor, each property of the class gets its initializer
// or its uninitialized value, so what a virtual method called from that constructor wrote to
// a property of a subclass is replaced, at every level of the chain.
TEST_CASE("construction: properties a base constructor wrote are initialized again") {
    CHECK(run_capture(R"(
        module m;
          class H; endclass
          event shared_ev;
          class A;
            function new(); hook(); endfunction
            virtual function void hook(); endfunction
          endclass
          class B extends A;
            int bi = 4;
            int bp;
            function new(); super.new(); $display("B %0d %0d", bi, bp); endfunction
          endclass
          class C extends B;
            int i;
            int j = 7;
            string s;
            int q[$];
            H h;
            event e = shared_ev;
            function new(); super.new(); $display("C %0d %0d '%s' %0d %0d %0d", i, j, s, q.size(), h == null, e == shared_ev); endfunction
            virtual function void hook();
              H made = new;
              bi = 9; bp = 9; i = 9; j = 9; s = "written"; q.push_back(9); h = made; e = null;
              $display("hook %0d '%s' %0d %0d", i, s, q.size(), h != null);
            endfunction
          endclass
          initial begin C c = new; end
        endmodule
    )") == "hook 9 'written' 1 1\n"
           "B 4 0\n"
           "C 0 7 '' 0 1 1\n");
}

// The arguments are evaluated and copied before the object's properties are initialized
// (LRM 8.7, 13.5.1): a by-value formal keeps the value its actual had, and what the base
// constructor writes through a ref to a subclass property is replaced by the initialization.
TEST_CASE("construction: by-value and ref arguments that name the object's own properties") {
    CHECK(run_capture(R"(
        module m;
          class A;
            function new(int unused, string v, int n, int w[$], int k, ref int x, ref int r[$]);
              $display("by value %0d %0d", v.len() == n, w.size() == k);
              x = 9;
              r.push_back(9);
              $display("by ref %0d %0d", x, r[r.size() - 1]);
            endfunction
          endclass
          class B extends A;
            string s;
            int q[$];
            int x = 3;
            int z[$];
            function new(); super.new(fill(), s, s.len(), q, q.size(), x, z); endfunction
            function int fill();
              s = "a string long enough to live on the heap";
              q.push_back(1);
              return 0;
            endfunction
          endclass
          initial begin
            B b = new;
            $display("after %0d %0d", b.x, b.z.size());
          end
        endmodule
    )") == "by value 1 1\n"
           "by ref 9 9\n"
           "after 3 0\n");
}

// LRM 8.11, 13.5.3: `this` in a default argument value is the object the subroutine is called
// on, also in a default written on an extern prototype.
TEST_CASE("this in a default argument value is the called object") {
    CHECK(run_capture(R"(
        module m;
          class B;
            B me;
            int p = 4;
            function new(B b = this); me = b; endfunction
            function int f(B b = this, int q = this.p); return (b == this) * 100 + q; endfunction
            extern function int g(B b = this, int q = this.p);
          endclass
          function int B::g(B b, int q); return (b == this) * 100 + q; endfunction
          class Caller;
            int p = 8;
            function void call(B b); $display("%0d %0d", b.f(), b.g()); endfunction
          endclass
          initial begin
            B b = new;
            Caller c = new;
            $display("%0d", b.me == b);
            c.call(b);
          end
        endmodule
    )") == "1\n104 104\n");
}

// LRM 8.15: super.new shall be the first statement executed, which one in a begin-end block
// or after a label is.
TEST_CASE("super.new inside begin-end or after a label calls the base constructor") {
    CHECK(run_capture(R"(
        module m;
          class Base;
            int v;
            function new(int n = 1); v = n; endfunction
          endclass
          class Blocked extends Base;
            function new(int x); begin super.new(x); end endfunction
          endclass
          class Labelled extends Base;
            function new(int x); first: super.new(x + 1); endfunction
          endclass
          class Nested extends Base;
            function new(int x); begin : outer begin super.new(x + 2); end end endfunction
          endclass
          initial begin
            Blocked a = new(5);
            Labelled b = new(5);
            Nested c = new(5);
            $display("%0d %0d %0d", a.v, b.v, c.v);
          end
        endmodule
    )") == "5 6 7\n");
}

// LRM 8.17: super.new shall be the first executable statement of the constructor. A call
// after another statement is refused at the call alone: the base arguments it names are
// not also reported as missing. A derived constructor with no super.new still reports them.
TEST_CASE("class: a super.new after another statement is refused at the call alone") {
    constexpr std::string_view bodies[] = {
        "d = 1; super.new(2);",
        "begin d = 1; super.new(2); end",
        "if (d == 0) super.new(2);",
    };
    for (const auto body : bodies) {
        const LowerResult r      = lower_text("module m;\n"
                                              "  class Base; function new(int n); endfunction endclass\n"
                                              "  class Derived extends Base;\n"
                                              "    int d;\n"
                                              "    function new(); " +
                                              std::string(body) +
                                              " endfunction\n"
                                              "  endclass\n"
                                              "endmodule\n");
        int               errors = 0;
        for (const auto& d : r.diagnostics) {
            if (d.severity == Severity::Error) {
                errors++;
                CHECK(d.message.find("must provide arguments") == std::string::npos);
            }
        }
        CHECK_MESSAGE(errors == 1, body);
        clotho::test::check_error(r, ErrorReason::Illegal, "can only be called from the first statement");
    }

    const LowerResult none = lower_text("module m;\n"
                                        "  class Base; function new(int n); endfunction endclass\n"
                                        "  class Derived extends Base;\n"
                                        "    function new(); endfunction\n"
                                        "  endclass\n"
                                        "endmodule\n");
    clotho::test::check_error(none, ErrorReason::Illegal, "must provide arguments");
}

// LRM 8.9, 10.4.2: a static property is one variable of the class, so it takes a
// nonblocking assignment however it is named, updated in the NBA region.
TEST_CASE("class static property: a nonblocking assignment through every spelling") {
    CHECK(run_capture(R"(
        module top;
            class C;
                static int sp, st, sm;
                task put(); sm <= 3; endtask
                task scoped(); C::st <= 2; endtask
            endclass
            C h = new;
            initial begin
                h.sp <= 1;
                h.scoped();
                h.put();
                $display("%0d %0d %0d", C::sp, C::st, C::sm);
                #1 $display("%0d %0d %0d", C::sp, C::st, C::sm);
            end
        endmodule
    )") == "0 0 0\n1 2 3\n");
}

// LRM 8.17: a name clash between a derived constructor argument and an argument
// inherited through `default` is reported at the derived argument.
TEST_CASE("default constructor argument name clash is reported at the derived argument") {
    const std::string before_default = fails(R"(module t;
  class Base;
    function new(int a);
    endfunction
  endclass
  class Derived extends Base;
    function new(int a, default);
    endfunction
  endclass
endmodule
)");
    CHECK(before_default.find(":7:22: error: redefinition of 'a'") != std::string::npos);

    const std::string after_default = fails(R"(module t;
  class Base;
    function new(int a);
    endfunction
  endclass
  class Derived extends Base;
    function new(default, int a);
    endfunction
  endclass
endmodule
)");
    CHECK(after_default.find(":7:31: error: redefinition of 'a'") != std::string::npos);

    CHECK(run_capture(R"(
        module t;
          class Base;
            int x;
            function new(int a = 3); x = a; endfunction
          endclass
          class Derived extends Base;
            int y;
            function new(int b, default); y = b; endfunction
          endclass
          initial begin
            Derived d = new(4, 5);
            $display("%0d %0d", d.x, d.y);
          end
        endmodule
    )") == "5 4\n");
}

// LRM 8.6, 18.5, 19.4, 23.11: an enum label declared later in a class is visible to
// the class's methods, constraints and covergroups, and one in a bind target is visible
// to a bind written before the target. A module body still requires declare-before-use.
TEST_CASE("enum label forward reference in classes and bind directives") {
    CHECK(run_capture(R"(
        module t;
          class B;
            function int lab(); return LC; endfunction
            enum {LD, LC} en2;
          endclass
          B b;
          initial begin b = new; $display("%0d", b.lab()); end
        endmodule
    )") == "1\n");

    const LowerResult cg = lower_text(R"(
        module t;
          class B;
            covergroup cg;
              coverpoint en2 { bins c = {LC}; }
            endgroup
            enum {LD, LC} en2;
            function new(); cg = new(); endfunction
          endclass
          initial begin B b = new(); b.cg.sample(); end
        endmodule
    )");
    REQUIRE_MESSAGE(cg.ok, cg.diagnostic_text());

    CHECK(run_capture(R"(
        bind tgt chk #(.P(A)) c(.x(A));
        module chk #(P = 1)(input int x);
          initial #1 $display("chk %0d %0d", P, x);
        endmodule
        module tgt;
          enum {Z, A = 5} e;
        endmodule
        module t;
          tgt i();
        endmodule
    )") == "chk 5 5\n");

    CHECK(fails(R"(
        module t;
          initial $display("%0d", LC);
          enum {LD, LC} en2;
        endmodule
    )")
            .find("used before its declaration") != std::string::npos);

    CHECK(fails(R"(
        module t;
          function int lab(); return LC; endfunction
          enum {LD, LC} en2;
        endmodule
    )")
            .find("used before its declaration") != std::string::npos);

    CHECK(fails(R"(
        module t;
          class B;
            int x = LC;
            enum {LD, LC} en2;
          endclass
        endmodule
    )")
            .find("used before its declaration") != std::string::npos);
}

// LRM 8.17, 8.18: `default` cannot reach a local base constructor (even in an unused
// class) or inherit a default value that refers to a local member through a handle.
TEST_CASE("default constructor checks visibility of base constructor and default expressions") {
    CHECK(fails(R"(
        class Base; local function new(int a); endfunction endclass
        class A extends Base(default);
          static int n = 3;
          static function int f(); return n; endfunction
        endclass
        module t; initial $display("%0d", A::f()); endmodule
    )")
            .find("local") != std::string::npos);

    CHECK(fails(R"(
        class Base; local function new(int a = 1); endfunction endclass
        class A extends Base;
          function new(int x, default); endfunction
        endclass
        module t; endmodule
    )")
            .find("local") != std::string::npos);

    CHECK(fails(R"(
        class Base;
          local int loc = 5;
          static Base inst;
          int v;
          function new(int a = (inst == null) ? 1 : inst.loc); v = a; endfunction
        endclass
        class A extends Base(default); endclass
        module t;
          A a, b;
          initial begin a = new; Base::inst = a; b = new; $display("%0d", b.v); end
        endmodule
    )")
            .find("local") != std::string::npos);

    CHECK(run_capture(R"(
        class Base;
          protected int p = 5;
          static Base inst;
          int v;
          protected function new(int a = (inst == null) ? 1 : inst.p); v = a; endfunction
        endclass
        class A extends Base(default); endclass
        module t;
          A a, b;
          initial begin a = new; Base::inst = a; b = new; $display("%0d", b.v); end
        endmodule
    )") == "5\n");
}

// LRM 8.17, 8.24: an extern constructor prototype using `default` must be deferred
// until the class resolves its base class, like an inline constructor.
TEST_CASE("extern function new with default inherits base constructor arguments (LRM 8.17, 8.24)") {
    CHECK(run_capture(R"(
        class A;
            int v;
            function new(int x); v = x; endfunction
        endclass
        class B extends A;
            extern function new(int k, default);
        endclass
        function B::new(int k, default);
            super.new(default);
            $display("ext %0d %0d", v, k);
        endfunction
        class C extends A;
            extern function new(default);
        endclass
        function C::new(default);
            $display("imp %0d", v);
        endfunction
        module t;
            B b;
            C c;
            initial begin
                b = new(8, 9);
                c = new(7);
            end
        endmodule
    )") == "ext 9 8\nimp 7\n");

    CHECK(run_capture(R"(
        class A;
            int v;
            extern function new(int x);
        endclass
        function A::new(int x); v = x; endfunction
        class B extends A;
            extern function new(int k, default);
        endclass
        function B::new(int k, default);
            $display("both %0d %0d", v, k);
        endfunction
        module t;
            B b;
            initial b = new(3, 4);
        endmodule
    )") == "both 4 3\n");

    const LowerResult no_base = lower_text(R"(
        class B;
            extern function new(default);
        endclass
        function B::new(default); endfunction
        module t; B b; initial b = new; endmodule
    )");
    CHECK_FALSE(no_base.ok);
    CHECK_MESSAGE(no_base.diagnostic_text().find("does not have a super class") != std::string::npos,
                  no_base.diagnostic_text());
}

// LRM 8.19: an instance constant is assigned only in the constructor of the class that declares
// it. A constructor of another class, a derived one included, may not assign it, nor may a
// method call that changes it.
TEST_CASE("an instance constant is assigned only by a constructor of its own class") {
    CHECK(fails(R"(
        class A; const int q[$]; function new(); q.push_back(1); endfunction endclass
        class B; function new(A a); a.q.push_back(2); endfunction endclass
        module t; initial begin A a; B b; a = new; b = new(a); end endmodule
    )")
            .find("read-only variable") != std::string::npos);

    CHECK(fails(R"(
        class A; const int v; function new(); v = 1; endfunction endclass
        class B; function new(A a); a.v = 2; endfunction endclass
        module t; initial begin A a; B b; a = new; b = new(a); end endmodule
    )")
            .find("read-only variable") != std::string::npos);

    CHECK(fails(R"(
        class A; const int v; endclass
        class D extends A; function new(); super.new(); v = 3; endfunction endclass
        module t; initial begin D d; d = new; end endmodule
    )")
            .find("read-only variable") != std::string::npos);

    CHECK(run_capture(R"(
        module t;
            class A;
                const int v;
                const int q[$];
                function new(); v = 1; q.push_back(1); endfunction
            endclass
            initial begin
                A a = new;
                $display("%0d %p", a.v, a.q);
            end
        endmodule
    )") == "1 '{1}\n");
}

// LRM 8.23: `A::f()` names A's version of the method, as `super.f()` does (LRM 8.15), so it
// does not dispatch on the object. `f()` and `this.f()` stay virtual, and so does a call through
// a handle, which `super.obj.f()` is: the handle's object decides.
TEST_CASE("a call through a class scope runs the named class's method, not the override") {
    CHECK(run_capture(R"(
        module m;
            class A;
                virtual function string f(); return "A"; endfunction
                virtual task t(); $display("tA"); endtask
            endclass
            class B extends A;
            endclass
            class C extends B;
                virtual function string f(); return "C"; endfunction
                virtual task t(); $display("tC"); endtask
                function string by_class(); return A::f(); endfunction
                function string by_base(); return B::f(); endfunction
                function string bare(); return f(); endfunction
                function string via_this(); return this.f(); endfunction
                task t_by_class(); A::t(); endtask
                task t_bare(); t(); endtask
            endclass
            class P#(type T = int);
                virtual function string f(); return "P"; endfunction
            endclass
            class Q extends P#(int);
                virtual function string f(); return "Q"; endfunction
                function string base_f(); return P#(int)::f(); endfunction
            endclass
            class I extends A;
                virtual function string f(); return "I"; endfunction
            endclass
            class Holder;
                A obj;
            endclass
            class Sub extends Holder;
                function string via(); return super.obj.f(); endfunction
            endclass
            initial begin
                C c = new;
                Q q = new;
                Sub s = new;
                I i = new;
                s.obj = i;
                $display("%s %s %s %s", c.by_class(), c.by_base(), c.bare(), c.via_this());
                c.t_by_class();
                c.t_bare();
                $display("%s", q.base_f());
                $display("%s", s.via());
            end
        endmodule
    )") == "A A C C\ntA\ntC\nP\nI\n");
}

// LRM 8.15, 8.23: parentheses around such a call, or a cast, change nothing. The call in `f` itself
// would never end if it ran the object's version.
TEST_CASE("a call through super or a class scope in parentheses runs the named class's method") {
    CHECK(run_capture(R"(
        module t;
            class A;
                virtual function int f(); return 1; endfunction
                virtual function A mk(); return null; endfunction
            endclass
            class B extends A;
                virtual function int f(); return (super.f()) + 10; endfunction
                virtual function A mk(); return this; endfunction
                function void go();
                    int i = 100;
                    A h;
                    i += (super.f());
                    h = (A::mk());
                    $display("%0d %0d %0d %0d", (A::f()), ((super.f())), int'(A::f()), -(A::f()));
                    $display("%0d %0d %0d", i, h == null, (f()));
                endfunction
            endclass
            B b = new;
            initial b.go();
        endmodule
    )") == "1 1 1 -1\n101 1 11\n");
}

// LRM 8.23, 8.15, 11.12: `A::f()` and `super.f()` keep their class-scoped syntax
// when passed through a `let` argument, parenthesized, or nested.
TEST_CASE("A::f() and super.f() stay statically bound through a let argument") {
    CHECK(run_capture(R"(
        module m;
            class A;
                virtual function int f(); return 1; endfunction
            endclass
            class B extends A;
                virtual function int f(); return 2; endfunction
                task go();
                    let L1(a) = a;
                    let L2(a) = (a);
                    let L3(int a) = a;
                    let L4(bit a) = a;
                    let L5(a) = L1(a);
                    $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d",
                             L1(A::f()), (L1(A::f())), L2(A::f()), L1((A::f())),
                             L3(A::f()), L4(A::f()), L5(A::f()), L1(super.f()),
                             L1(this.f()));
                endtask
            endclass
            B b;
            initial begin b = new; b.go(); end
        endmodule
    )") == "1 1 1 1 1 1 1 1 2\n");
}

// LRM 20.6.2, 6.23: `$bits` and `type` read the type of a call and do not make it.
TEST_CASE("a pure virtual method can be named where the call is not evaluated") {
    CHECK(run_capture(R"(
        virtual class C; pure virtual function byte f(); endclass
        class D extends C;
            virtual function byte f(); return 7; endfunction
            function void go();
                var type(C::f()) v = 8'h85;
                $display("%0d %0d", $bits(C::f() + 16'd0), v);
            endfunction
        endclass
        module t; D d = new; initial d.go(); endmodule
    )") == "16 -123\n");
}

// LRM 8.21: a pure virtual method has no implementation, so a call that names it through `super`
// or a class scope is an error at the call. A call through a handle or a bare name dispatches to
// the implementation of the object, and an implementation in between is what `super` reaches.
TEST_CASE("a pure virtual method cannot be called through super or a class scope") {
    const std::string direct = fails(R"(
        virtual class C; pure virtual function int f(); endclass
        class D extends C; virtual function int f(); return super.f(); endfunction endclass
        module t; D d = new; initial $display(d.f()); endmodule
    )");
    CHECK(direct.find("pure virtual method 'f'") != std::string::npos);

    // The method that makes such a call need not be called itself for the design to be illegal.
    const std::string never = fails(R"(
        virtual class C; pure virtual function int f(); endclass
        class D extends C; virtual function int f(); return (super.f()); endfunction endclass
        module t; endmodule
    )");
    CHECK(never.find("pure virtual method 'f'") != std::string::npos);

    CHECK(fails(R"(
        virtual class C; pure virtual function int f(); endclass
        class D extends C; virtual function int f(); return C::f(); endfunction endclass
        module t; D d = new; initial $display(d.f()); endmodule
    )")
            .find("pure virtual method 'f'") != std::string::npos);

    // Two levels: D is abstract and inherits f pure from C.
    CHECK(fails(R"(
        virtual class C; pure virtual function int f(); endclass
        virtual class D extends C; endclass
        class E extends D; virtual function int f(); return super.f(); endfunction endclass
        module t; E e = new; initial $display(e.f()); endmodule
    )")
            .find("pure virtual method 'f'") != std::string::npos);

    // The redeclaration in D is pure, though C implements f.
    CHECK(fails(R"(
        class C; virtual function int f(); return 1; endfunction endclass
        virtual class D extends C; pure virtual function int f(); endclass
        class E extends D; virtual function int f(); return super.f(); endfunction endclass
        module t; E e = new; initial $display(e.f()); endmodule
    )")
            .find("pure virtual method 'f'") != std::string::npos);

    CHECK(run_capture(R"(
        module t;
            virtual class C;
                pure virtual function int f();
                function int g(); return f() + 100; endfunction
            endclass
            virtual class M extends C;
                virtual function int f(); return 5; endfunction
            endclass
            class D extends M;
                virtual function int f(); return super.f() + 1; endfunction
            endclass
            initial begin
                D d = new;
                C h = d;
                $display("%0d %0d", h.f(), h.g());
            end
        endmodule
    )") == "6 106\n");
}

// Every pair of a table of types: slang's two relations over type arguments are
// symmetric, and types they equate hash alike, which its hash maps rely on.
TEST_CASE("type argument relations are symmetric and agree with the type hash") {
    slang::ast::Compilation compilation;
    compilation.addSyntaxTree(slang::syntax::SyntaxTree::fromText(R"(
        interface I #(type T = int);
            T v;
        endinterface
        module top;
            class C #(type T = int);
            endclass
            typedef bit t_bit; typedef bit [0:0] t_bit1; typedef logic t_logic;
            typedef logic [0:0] t_logic1; typedef reg t_reg;
            typedef int t_int; typedef bit signed [31:0] t_vec32; typedef integer t_integer;
            typedef logic signed [31:0] t_lvec32; typedef byte t_byte; typedef bit signed [7:0] t_vec8;
            typedef bit [1:0][3:0] t_matrix; typedef t_bit1 [7:0] t_of_bit1; typedef bit [7:0] t_of_bit;
            typedef real t_real; typedef realtime t_realtime; typedef shortreal t_shortreal;
            typedef string t_string; typedef chandle t_chandle; typedef event t_event;
            typedef enum {A} t_enum; typedef enum {B} t_enum2;
            typedef struct {logic [0:0] a;} t_struct_vector;
            typedef struct {logic a;} t_struct_scalar;
            typedef struct {logic a;} t_struct_scalar2;
            typedef struct packed {logic [0:0] a;} t_packed_vector;
            typedef struct packed {logic a;} t_packed_scalar;
            typedef union {int i; byte b;} t_union;
            typedef union tagged {int i; byte b;} t_tagged;
            typedef int t_ints[2]; typedef t_vec32 t_vecs[2];
            typedef logic t_logics[2]; typedef logic [0:0] t_logic1s[2];
            typedef int t_queue[$]; typedef int t_bounded[$:1]; typedef t_vec32 t_vec_queue[$];
            typedef int t_queues[$:1][$]; typedef int t_dynamic[];
            typedef int t_assoc[int]; typedef int t_vec_assoc[bit signed [31:0]];
            typedef int t_string_assoc[string]; typedef int t_wildcard[*];
            typedef virtual I t_vif; typedef virtual I t_vif_again;
            typedef virtual I#(logic) t_vif_scalar; typedef virtual I#(logic [0:0]) t_vif_vector;
            typedef C#(int) t_class_int; typedef C#(t_vec32) t_class_vec;
            typedef C#(logic) t_class_scalar; typedef C#(logic [0:0]) t_class_vector;
        endmodule
    )"));
    for (const slang::Diagnostic& d : compilation.getAllDiagnostics()) {
        REQUIRE_FALSE(d.isError());
    }

    std::map<std::string_view, const slang::ast::Type*> types;
    const slang::ast::InstanceBodySymbol& top = compilation.getRoot().topInstances[0]->body;
    for (const slang::ast::TypeAliasType& alias : top.membersOfType<slang::ast::TypeAliasType>()) {
        types.emplace(alias.name, &alias.getCanonicalType());
    }
    REQUIRE(types.size() >= 40);

    for (const auto& [left_name, left] : types) {
        for (const auto& [right_name, right] : types) {
            INFO(left_name, " and ", right_name);
            const bool specialization = left->isSameSpecialization(*right);
            const bool elaboration    = left->isSameElaboration(*right);
            CHECK(specialization == right->isSameSpecialization(*left));
            CHECK(elaboration == right->isSameElaboration(*left));
            if (specialization || elaboration) {
                CHECK(left->hash() == right->hash());
            }
        }
    }

    const auto specialization = [&](std::string_view l, std::string_view r) {
        return types.at(l)->isSameSpecialization(*types.at(r));
    };
    const auto elaboration = [&](std::string_view l, std::string_view r) {
        return types.at(l)->isSameElaboration(*types.at(r));
    };
    CHECK(specialization("t_int", "t_vec32"));
    CHECK_FALSE(elaboration("t_int", "t_vec32"));
    CHECK(specialization("t_logic", "t_reg"));
    CHECK_FALSE(specialization("t_logic", "t_logic1"));
    CHECK_FALSE(specialization("t_logics", "t_logic1s"));
    CHECK_FALSE(specialization("t_of_bit", "t_of_bit1"));
    CHECK_FALSE(specialization("t_vif_scalar", "t_vif_vector"));
    CHECK_FALSE(specialization("t_class_scalar", "t_class_vector"));
    CHECK(specialization("t_vif", "t_vif_again"));
    CHECK(specialization("t_assoc", "t_vec_assoc"));
    CHECK_FALSE(specialization("t_struct_scalar", "t_struct_scalar2"));
    CHECK_FALSE(elaboration("t_struct_scalar", "t_struct_scalar2"));
    CHECK_FALSE(elaboration("t_struct_scalar", "t_struct_vector"));
    CHECK_FALSE(elaboration("t_packed_scalar", "t_packed_vector"));
    {
        // Today's behavior: 6.22.1 f) would make these two queue types match.
        CHECK_FALSE(specialization("t_queue", "t_bounded"));
    }
}

// LRM 8.25: matching type arguments (6.22.1) give one specialization, and others
// their own.
TEST_CASE("matching type arguments give one class specialization") {
    CHECK(run_capture(R"(
        interface I; endinterface
        class S #(type T = int);
            static int hits;
        endclass
        typedef int int_alias;
        typedef virtual I vi_t;
        module top;
            virtual I va;
            initial begin
                S#(int)::hits = 1;
                S#(virtual I)::hits = 2;
                S#(logic)::hits = 3;
                S#(logic [0:0])::hits = 4;
                $display("%0d %0d %0d", S#(bit signed [31:0])::hits, S#(int_alias)::hits, S#(vi_t)::hits);
                $display("%0d %0d", S#(reg)::hits, S#(logic [0:0])::hits);
            end
        endmodule
    )") == "1 1 2\n3 4\n");
}

// Types that match but that `$typename` or a field tells apart give module
// instances bodies of their own, so an error in one of them is reported.
TEST_CASE("an instance whose type argument can be told apart is checked") {
    for (const std::string_view types : { "int a_t; typedef bit signed [31:0] b_t;",
                                          "struct {logic [0:0] f;} a_t; typedef struct {logic f;} b_t;" }) {
        const LowerResult r = lower_text(R"(
            module m #(parameter type T = int);
                T v;
                if ($typename(T) != "int") begin : g
                    initial v.f[0] = 1'b1;
                end
            endmodule
            module top;
                typedef )" + std::string(types) + R"(
                m #(.T(a_t)) a();
                m #(.T(b_t)) b();
            endmodule
        )");
        CHECK_FALSE(r.ok);
    }
}

// LRM 6.22.1 d), 25.9, 20.10.1: two structs declared apart with the same fields do not
// match, so virtual interfaces and module instances parameterized on them stay distinct.
TEST_CASE("separately declared structs with identical fields stay distinct (LRM 6.22.1 d)") {
    CHECK(run_capture(R"(
        package p;
            typedef struct { int a; } a_t;
            typedef struct { int a; } b_t;
        endpackage
        interface I #(type T = int);
            T v;
        endinterface
        module top;
            I #(p::a_t) ia();
            I #(p::b_t) ib();
            virtual I #(p::a_t) va;
            virtual I #(p::b_t) vb;
            p::b_t w;
            initial begin
                ib.v.a = 42;
                vb = ib;
                w = vb.v;
                $display("%0d %s", w.a, $typename(vb.v));
            end
        endmodule
    )") == "42 struct{int a;}p::b_t\n");

    const LowerResult r = lower_text(R"(
        package p;
            typedef struct { int a; } a_t;
            typedef struct { int a; } b_t;
        endpackage
        module m #(parameter type T = int);
            if (type(T) == type(p::b_t)) begin : g
                $error("b_t is not allowed");
            end
        endmodule
        module top;
            m #(p::a_t) a();
            m #(p::b_t) b();
        endmodule
    )");
    CHECK_FALSE(r.ok);
}

// LRM 8.25: a class type parameter that defaults to an anonymous struct, union, or enum
// yields one specialization across uses with the same earlier parameters, and stays
// distinct from a separately declared type override.
TEST_CASE("class type parameter defaulting to anonymous struct or enum (LRM 8.25)") {
    CHECK(run_capture(R"(
        class SP #(type U = struct packed { int a; });
            static int s;
            U u;
            int n;
        endclass
        class SU #(type U = struct { int a; });
            static int n;
        endclass
        class UU #(type U = union { int a; byte b; });
            static int n;
        endclass
        class SE #(type U = enum { A, B });
            static int n;
            static function int first(); return A; endfunction
        endclass
        class SW #(int W = 4, type U = struct packed { logic [W-1:0] a; });
            int n;
            static function int bits(); return $bits(U); endfunction
        endclass
        module top;
            SP    pd;
            SP#() pa, pb;
            SW#(4) w4a, w4b;
            SW#(8) w8;
            initial begin
                pa = new;
                pa.n = 3;
                pb = pa;
                pd = pa;
                SP#()::s = 4;
                SU#()::n = 5;
                UU#()::n = 6;
                SE#()::n = 7;
                w4a = new;
                w4a.n = 9;
                w4b = w4a;
                $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         pb.n, pd.n, SP#(type(pa.u))::s, SU#()::n, UU#()::n, SE#()::n,
                         SE#()::first(), w4b.n, SW#(4)::bits(), SW#(8)::bits());
            end
        endmodule
    )") == "3 3 4 5 6 7 0 9 4 8\n");

    // A separately declared struct with the same fields is a different type (6.22.1 d).
    const LowerResult r = lower_text(R"(
        class SP #(type U = struct packed { int a; });
            int n;
        endclass
        typedef struct packed { int a; } other_t;
        module top;
            SP#() a;
            SP#(other_t) b;
            initial begin
                a = new;
                b = a;
            end
        endmodule
    )");
    CHECK_FALSE(r.ok);
}

// LRM 8.25: value parameters are the same only if their types match too. A default type can depend
// on that type, which the value does not show.
TEST_CASE("classes with a default anonymous type differ by the types of their value parameters") {
    CHECK(run_capture(R"(
        class C #(parameter P = 1, type U = struct packed { logic [$bits(P)-1:0] a; });
            static int n; U u;
        endclass
        module t;
            C#(8'd5) x = new; C#(5) y = new;
            initial begin
                x.u = '1; y.u = '1;
                C#(8'd5)::n = 1; C#(5)::n = 2;
                $display("%0d %h %0d %h", $bits(x.u), x.u, $bits(y.u), y.u);
                $display("%0d %0d", C#(8'd5)::n, C#(5)::n);
            end
        endmodule
    )") == "8 ff 32 ffffffff\n1 2\n");
}

// LRM 8.25: `C#()` is one class, also where a default refers to an earlier default.
TEST_CASE("the default specialization is one class whatever its defaults refer to") {
    CHECK(run_capture(R"(
        class A #(type U = struct packed { int a; }, type V = U); static int n; V v; endclass
        class E #(type T = enum { P0, P1, P2 }, parameter T D = P2); static int n; T t = D; endclass
        module t;
            A a = new; A#() b;
            E e = new; E#() f;
            initial begin
                b = a; b.v = 7; f = e;
                A#()::n = 4; E#()::n = 5;
                $display("%0d %0d %0d %0d", a.v, A#()::n, E#()::n, f.t);
            end
        endmodule
    )") == "7 4 5 2\n");
}

// LRM 25.9: two handles of one interface type can be assigned to each other. Each use of the
// interface evaluates its default type again.
TEST_CASE("uses of an interface with a default anonymous type are one type") {
    CHECK(run_capture(R"(
        interface I #(type T = struct { int a; }); T v; endinterface
        class DB #(type T = int); static int n; endclass
        class Drv; virtual I vif; function void set(virtual I v); vif = v; endfunction endclass
        module t;
            virtual I v1, v2; Drv d = new;
            initial begin
                v2 = v1; d.set(v1);
                DB#(virtual I)::n = 3;
                $display("%0d %0d %0d", v2 == v1, d.vif == null, DB#(virtual I)::n);
            end
        endmodule
    )") == "1 1 3\n");
}

// LRM 8.18, 23.9 (docs/LRM_NOTES.md note 155): a local member of a base class is not
// visible in a subclass, so unqualified lookup continues in enclosing scopes.
// Qualified this.x / super.x and a missing outer name still report the local-member error.
TEST_CASE("subclass unqualified lookup skips base class local member and searches outward") {
    CHECK(run_capture(R"(
        module t;
            int x = 5;
            function automatic int f(); return 6; endfunction
            class Base;
                local int x = 1;
                local function int f(); return 2; endfunction
                function int read(); return x; endfunction
                function int call(); return f(); endfunction
            endclass
            class Derived extends Base;
                function int read_outer(); return x; endfunction
                function int call_outer(); return f(); endfunction
            endclass
            initial begin
                Derived d = new;
                $display("%0d %0d %0d %0d", d.read(), d.call(), d.read_outer(), d.call_outer());
            end
        endmodule
    )") == "1 2 5 6\n");

    const LowerResult bad_this = lower_text(R"(
        module t;
            int x = 5;
            class Base; local int x = 1; endclass
            class Derived extends Base;
                function int read(); return this.x; endfunction
            endclass
        endmodule
    )");
    CHECK_FALSE(bad_this.ok);

    const LowerResult bad_missing = lower_text(R"(
        module t;
            class Base; local int x = 1; endclass
            class Derived extends Base;
                function int read(); return x; endfunction
            endclass
        endmodule
    )");
    CHECK_FALSE(bad_missing.ok);
}
