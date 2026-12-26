#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Subprocess.h"

#include <slang/syntax/AllSyntax.h>
#include <slang/syntax/SyntaxTree.h>

using namespace clotho;
using test::reject;
using test::run_capture;

// Constrained randomization, step 1: everything reachable without a solver
// (docs/design/constrained-randomization.md). Every case below was scored against
// Verilator 5.050, which implements a usable subset; iverilog 13 cannot run any of
// it, so where Verilator declines the behaviour is pinned to the LRM text and the
// comment says so.
//
// Draws are run-stable (a process seeds from its index, an object from one draw of
// its creating thread), but no test pins their values: each asserts the property
// under test, computed in the design so the expected stdout stays exact.

// -- 6. Random stability (LRM 18.14.2) --------------------------------------

// Two runs of one design draw the same values. The values themselves are not
// checked: the stream is clotho's own, as LRM 18.13 leaves the algorithm
// unspecified, exactly as for $urandom.
TEST_CASE("the per-object stream is reproducible run to run (LRM 18.14.2)") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                rand bit [15:0] a;
                rand bit [15:0] b;
            endclass
            initial begin
                automatic C c = new();
                for (int i = 0; i < 3; i++) begin
                    void'(c.randomize());
                    $display("%0d %0d", c.a, c.b);
                end
            end
        endmodule
    )";
    const std::string first = run_capture(src);
    CHECK(first == run_capture(src));
    CHECK(first.find('\n') != std::string::npos);
}

// -- std::randomize with class handles (LRM 18.12) ----------------------------

// An element of an unpacked array is an argument (LRM 6.24.3, 18.12; LRM_NOTES
// 162). Its index is that of the call, also when a hook changes the variable that gave it,
// and an element of a static array leaves the array's other elements to the object.
TEST_CASE("std::randomize selects an element argument at the call") {
    constexpr std::string_view src = R"(
        module m;
            int i;
            bit [63:0] a [2];
            class C;
                static rand bit [63:0] s [3];
                function void pre_randomize(); i = 1; endfunction
            endclass
            initial begin
                automatic C c = new();
                void'(std::randomize(i, a[i])); // the i of the call, without a handle too
                $display("%0d %0d", a[0] != 0, a[1] != 0);
                a = '{0, 0};
                i = 0;
                void'(std::randomize(a[i], c));
                $display("%0d %0d", a[0] != 0, a[1] != 0);
                C::s = '{0, 0, 0};
                void'(std::randomize(C::s[0], c));
                $display("%0d %0d %0d", C::s[0] != 0, C::s[1] != 0, C::s[2] != 0);
                i = 2;
                C::s = '{0, 0, 0};
                void'(std::randomize(C::s[i], c));
                $display("%0d %0d %0d", C::s[0] != 0, C::s[1] != 0, C::s[2] != 0);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 0\n1 0\n1 1 1\n1 1 1\n");
}

// The index of an argument can make a call of its own, which is separate from the
// one it is an argument of.
TEST_CASE("std::randomize inside an argument of std::randomize") {
    constexpr std::string_view src = R"(
        module m;
            class C; rand bit [63:0] v; endclass
            C h, inner;
            bit g;
            bit [63:0] a [2];
            initial begin
                h = new();
                inner = new();
                for (int k = 0; k < 3; k++) begin
                    a = '{0, 0};
                    h.v = 0;
                    inner.v = 0;
                    void'(std::randomize(a[std::randomize(g, inner)], h));
                    $display("%0d %0d %0d %0d", a[0] != 0, a[1] != 0, h.v != 0, inner.v != 0);
                end
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 1 1 1\n0 1 1 1\n0 1 1 1\n");
}

// -- 7. The refusal surface --------------------------------------------------

// Every constraint form Clotho does not solve is named at the construct (PRINCIPLES.md:
// never silently accept). Whether a call reaches the class is known when it runs, so the
// design compiles with a warning, and such a call stops the run.
TEST_CASE("unimplemented constraint forms are warned of, each by its own message") {
    const auto refusal = [](std::string_view item, std::string_view message) {
        const LowerResult r = lower_text(std::string("module m;\n  class N; rand int v; endclass\n  class C;\n"
                                                   "    rand bit [3:0] x, y; rand N h; int q[$]; randc bit [1:0] r;\n"
                                                   "    rand int a[2];\n    constraint k { ") +
                                       std::string(item) +
                                       " }\n    function bit f(); return 1; endfunction\n  endclass\n"
                                       "  initial begin automatic C c = new(); $display(c.randomize()); end\nendmodule\n");
        CAPTURE(item);
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
        const std::string err = r.diagnostic_text();
        CHECK(err.find(message) != std::string::npos);
        CHECK(err.find(":6:") != std::string::npos);
    };
    refusal("x == f();", "a function call in a constraint is not supported");
    refusal("a.sum() == 1;", "an array reduction in a constraint is not supported");
    refusal("$clog2(x) == 2;", "$clog2 of a random variable in a constraint is not supported");
    refusal("r < 3;", "a constraint on a randc variable is not supported");
    refusal("x inside {q};", "a queue, dynamic array or associative array in an inside set");

}

#if !defined(_WIN32)
// What Clotho says when a constraint cannot be evaluated (LRM 18.5.12): the block and
// the source line of the item. A call without a solution says nothing.
TEST_CASE("an invalid constraint is reported with its block and item") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand bit [3:0] x;
                bit [3:0] n = 0;
                constraint none { x == 1; x == 2; }
                constraint bad { x != 0;
                                 x % n == 0; }
            endclass
            initial begin
                automatic C c = new();
                c.bad.constraint_mode(0);
                $display("%0d", c.randomize());
                c.none.constraint_mode(0);
                c.bad.constraint_mode(1);
                $display("%0d", c.randomize());
            end
        endmodule
    )");
    CHECK(run.out == "0\n0\n");
    CHECK(run.err.find("block 'bad' of class C cannot be evaluated") != std::string::npos);
    CHECK(run.err.find("x % n == 0;") != std::string::npos);
    CHECK(run.err.find("block 'none'") == std::string::npos);
}

// Clotho's choice (the LRM does not say): a combination of the random variables for which
// a constraint has an evaluation error is not a solution. Elsewhere such a read gives 0.
TEST_CASE("a combination with a random index outside its array is not a solution") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit [2:0] i;
            rand bit [1:0] a[4];
            constraint c { a[i] == 0; }
          endclass

          C c;
          bit seen[8];
          bit failed;

          initial begin
            c = new;
            repeat (1000) begin
              if (c.randomize() != 1) failed = 1;
              else if (c.i < 4 && c.a[c.i] != 0) failed = 1;
              seen[c.i] = 1;
            end
            $display("failed: %0d", failed);
            $write("i:");
            foreach (seen[k]) if (seen[k]) $write(" %0d", k);
            $write("\n");
          end
        endmodule
    )") == "failed: 0\ni: 0 1 2 3\n");
}

// A division by a random 0 that &&, ||, -> or an unselected ?: arm masks does not exclude
// the combination (LRM 11.4.7, 11.4.11).
TEST_CASE("a division by a random zero that a connective masks excludes nothing") {
    CHECK(run_capture(R"(
        module t;
          class P;
            rand bit [1:0] a, b;

            function void show(string name);
              bit seen[4][4];
              repeat (1000) if (this.randomize() == 1) seen[a][b] = 1;
              $write("%s:", name);
              foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
              $write("\n");
            endfunction
          endclass

          class And extends P;
            constraint c { !(b != 0 && a / b == 1); }
          endclass

          class Or extends P;
            constraint c { b == 0 || a / b == 1; }
          endclass

          class Implies extends P;
            constraint c { b != 0 -> a / b == 1; }
          endclass

          class Conditional extends P;
            constraint c { b == 0 ? a == 3 : a / b == 1; }
          endclass

          And n;
          Or o;
          Implies m;
          Conditional q;

          initial begin
            n = new;
            o = new;
            m = new;
            q = new;
            n.show("&&");
            o.show("||");
            m.show("->");
            q.show("?:");
          end
        endmodule
    )") == "&&: 00 01 02 03 10 12 13 20 21 23 30 31\n||: 00 10 11 20 22 30 32 33\n->: 00 10 11 20 22 30 32 33\n?:: 11 22 30 32 33\n");
}

// The same choice: !E is an error, so b is never 0.
TEST_CASE("negation does not turn an evaluation error into a solution") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit [1:0] a, b;
            constraint c { !(a / b == 0); }
          endclass

          C c;
          bit seen[4][4];
          bit failed;

          initial begin
            c = new;
            repeat (1000) begin
              if (c.randomize() != 1) failed = 1;
              seen[c.a][c.b] = 1;
            end
            $display("failed: %0d", failed);
            $write("ab:");
            foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
            $write("\n");
          end
        endmodule
    )") == "failed: 0\nab: 11 21 22 31 32 33\n");
}

// The same choice, of a remainder (LRM 11.4.3).
TEST_CASE("a remainder by a random zero is not a solution and does not fail the call") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit [1:0] a, b;
            constraint c { a % b == a; }
          endclass

          C c;
          bit seen[4][4];
          bit failed;

          initial begin
            c = new;
            repeat (1000) begin
              if (c.randomize() != 1) failed = 1;
              seen[c.a][c.b] = 1;
            end
            $display("failed: %0d", failed);
            $write("ab:");
            foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
            $write("\n");
          end
        endmodule
    )") == "failed: 0\nab: 01 02 03 12 13 23\n");
}

// A static variable is one variable however many objects of the call constrain it
// (LRM 18.4.2), so one solution satisfies them all.
TEST_CASE("a static variable constrained by two objects of one call takes one value") {
    CHECK(run_capture(R"(
        module m;
            class N;
                static rand bit [3:0] s;
                constraint k { s < 3; }
            endclass
            class M;
                rand bit [3:0] x;
                rand N n;
                constraint k { n.s > 1; x == n.s; }
            endclass
            class C;
                rand N a, b;
                rand M m;
            endclass
            initial begin
                automatic C c = new();
                c.a = new();
                c.b = new();
                c.m = new();
                c.m.n = c.a;
                repeat (3) $display("%0d %0d %0d", c.randomize(), c.a.s, c.m.x);
            end
        endmodule
    )") == "1 2 2\n1 2 2\n1 2 2\n");
}

// A rand variable read through a handle is random if its object is one of the call, and
// state if it is not (LRM 18.5.8).
TEST_CASE("a constraint reads an object of the call as random and another as state") {
    CHECK(run_capture(R"(
        module m;
            class N;
                rand bit [3:0] v;
            endclass
            class C;
                rand N n;
                rand bit [3:0] x;
            endclass
            initial begin
                automatic C c = new();
                automatic N other = new();
                c.n = new();
                other.v = 9;
                repeat (3) begin
                    $display("%0d %0d %0d", c.randomize() with { x == local::other.v; }, c.x, other.v);
                    $display("%0d %0d", c.randomize() with { x == local::c.n.v; x > 3; }, c.x == c.n.v && c.x > 3);
                end
            end
        endmodule
    )") == "1 9 9\n1 1\n1 9 9\n1 1\n1 9 9\n1 1\n");
}

// A static variable that the class's constraints and the inline block both name is one
// variable of the call, and is stored once.
TEST_CASE("inline constraints on static random variables") {
    CHECK(run_capture(R"(
        module m;
            class N;
                rand bit [3:0] a;
                static rand bit [3:0] s, t;
                constraint k { s < 3; a > 10; }
            endclass
            class C;
                rand N n;
                static rand bit [3:0] u;
            endclass
            initial begin
                automatic N h = new();
                automatic C c = new();
                c.n = new();
                for (int i = 0; i < 4; i++) begin
                    N::s = 9;
                    N::t = 0;
                    C::u = 0;
                    $display("%0d %0d %0d", h.randomize() with { s == 2; t == a; }, N::s, N::t == h.a);
                    N::s = 9;
                    $display("%0d %0d %0d", c.randomize() with { u == 7; }, C::u, N::s < 3);
                end
            end
        endmodule
    )") == "1 2 1\n1 7 1\n1 2 1\n1 7 1\n1 2 1\n1 7 1\n1 2 1\n1 7 1\n");
}

// An argument of std::randomize that is an element named by an index of the call: the
// block's reads of the same element are the variable, of any other the value it has.
TEST_CASE("inline constraints of std::randomize on an element named by a variable") {
    CHECK(run_capture(R"(
        module m;
            bit [7:0] a [4];
            int i, j;
            initial begin
                a = '{1, 2, 3, 4};
                i = 2;
                j = 2;
                $display("%0d", std::randomize(a[i]) with { a[j] == a[1] + a[3]; });
                $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
                $display("%0d", std::randomize(a[2], a[2]) with { a[i] == 9; });
                $display("%0d", a[2]);
                j = 3;
                $display("%0d %0d", std::randomize(a[i]) with { a[j] == 0; }, a[2]);
            end
        endmodule
    )") == "1\n1 2 6 4\n1\n9\n0 9\n");
}

TEST_CASE("a disable soft whose condition cannot be evaluated is reported with its block") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class N; bit on; endclass
            class C;
                rand bit [3:0] x;
                N n;
                constraint d { soft x == 1; if (n.on) disable soft x; }
            endclass
            initial begin
                automatic C c = new();
                $display("%0d", c.randomize());
            end
        endmodule
    )");
    CHECK(test::design_exit_code(run) == 0);
    CHECK(run.out == "0\n");
    CHECK(run.err.find("'disable soft' in block 'd' of randomize() of class C") != std::string::npos);
}

TEST_CASE("circular orderings are reported with a block of the circle") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand bit x, y;
                constraint a { solve x before y; }
                constraint b { solve y before x; }
            endclass
            initial begin
                automatic C c = new();
                $display("%0d", c.randomize());
            end
        endmodule
    )");
    CHECK(test::design_exit_code(run) == 0);
    CHECK(run.out == "0\n");
    CHECK(run.err.find("orderings of randomize() of class C are circular, through block") != std::string::npos);
}

// Factoring the product of two 32-bit primes is past the work of an exact draw, and
// ruling out other factors of it is past all the work of a call.
TEST_CASE("approximate values are warned of once, and a call that cannot be decided is fatal") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand bit [63:0] a, b;
                constraint k { a * b == 64'd9223372021822390277; a > 1; b > 1;
                               a < 64'h1_0000_0000; b < 64'h1_0000_0000; }
            endclass
            initial begin
                automatic C c = new();
                $display("%0d", c.randomize());
                $display("%0d", c.randomize());
                $display("%0d", c.randomize() with { a != 64'd2147483647; a != 64'd4294967291;
                                                      b != 64'd2147483647; b != 64'd4294967291; });
                $display("after");
            end
        endmodule
    )");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.out == "1\n1\n");
    const size_t warned = run.err.find("class C: the solver gave up drawing");
    CHECK(warned != std::string::npos);
    CHECK(run.err.find("class C: the solver gave up drawing", warned + 1) == std::string::npos);
    CHECK(run.err.find("reached its limit") != std::string::npos);
    CHECK(run.err.find("a constraint of block 'k' at ") != std::string::npos);
}

TEST_CASE("an unsupported constraint stops only a call on an object of its class") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class Unused;
                rand bit [3:0] x;
                rand int q[$];
                constraint k { foreach (q[i]) q[i] < x; }
            endclass
            class C;
                rand bit [3:0] x;
                function bit f(); return 1; endfunction
                constraint k { x == f(); }
            endclass
            initial begin
                automatic C c = new();
                $display("before");
                $display("%0d", c.randomize());
                $display("after");
            end
        endmodule
    )");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.out == "before\n");
    CHECK(run.err.find("a function call in a constraint is not supported") != std::string::npos);
}

TEST_CASE("constraint_mode() through a class scope on a replaced constraint is a run-time fatal") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class A;
                rand bit x;
                constraint c { x == 0; }
                function void off(); A::c.constraint_mode(0); endfunction
            endclass
            class B extends A;
                constraint c { x == 1; }
            endclass
            initial begin
                automatic A a = new();
                automatic B b = new();
                a.off();
                $display("off %0d", a.c.constraint_mode());
                b.off();
                $display("after");
            end
        endmodule
    )");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.out == "off 0\n");
    CHECK(run.err.find("that the object has replaced") != std::string::npos);
}
#endif

// A handle that refers to the object names its random variables (LRM 18.5.8); to another
// object, state variables.
TEST_CASE("a random variable read through a handle to the object is that variable") {
    CHECK(run_capture(R"(
        module m;
            class C;
                rand bit [3:0] x, y;
                rand bit [3:0] a[2];
                static rand bit [3:0] s;
                C other;
                constraint k { y == other.x; other.x < 4; foreach (a[i]) a[i] == other.a[i]; s == 2; other.s == 2; }
            endclass
            initial begin
                automatic C c = new(), d = new();
                automatic bit failed;
                c.other = c;
                repeat (100) begin
                    if (c.randomize() != 1 || c.y != c.x || c.x > 3) failed = 1;
                end
                $display("self %0d", failed);
                d.x = 3;
                d.a = '{5, 6};
                c.other = d;
                $display("%0d %0d %0d %0d %0d", c.randomize(), c.y, c.a[0], c.a[1], d.x);
                c.other = null;
                $display("%0d", c.randomize(null));
            end
        endmodule
    )") == "self 0\n1 3 5 6 3\n0\n");
}

// A nonrandom part of a constraint is evaluated as an expression is: an operand or arm that
// is not selected is not evaluated, so its index out of range is no error.
TEST_CASE("an unselected operand inside a nonrandom part of a constraint does not fault") {
    CHECK(run_capture(R"(
        module m;
            class C;
                rand bit x, y;
                bit a[2] = '{1, 1};
                int k = 5;
                constraint c { x == (k < 2 && a[k]); y == (k < 2 ? a[k] : 1'b1); }
            endclass
            initial begin
                automatic C o = new();
                $display("%0d %0d %0d", o.randomize(), o.x, o.y);
            end
        endmodule
    )") == "1 0 1\n");
}

// LRM 18.6.1 and 18.6.3: a randomize() call assigns the variables, also when a
// declaration initializer makes it, so what only the call reaches (a static rand
// variable, a static a hook uses) is initialized before it and not after.
TEST_CASE("statics that only randomize() reaches are initialized ahead of an initializer that calls it") {
    constexpr std::string_view src = R"(
        package p;
            class P;
                static int lim = 10;
                int got;
                function void pre_randomize(); got = lim; lim++; endfunction
            endclass
            function automatic int f(); P c = new; void'(c.randomize()); return c.got; endfunction
            int v = f();
        endpackage
        module m;
            class C;
                static rand bit [3:0] x = 7;
                static int log[$] = '{1, 2};
                int got;
                function void post_randomize();
                    static int calls = 10;
                    log.push_back(3);
                    got = calls++;
                endfunction
            endclass
            int drawn;
            function automatic int g();
                C c = new;
                void'(c.randomize());
                drawn = C::x;
                return c.got;
            endfunction
            int v = g();
            initial $display("%0d %0d %0d %0d %0d", p::v, p::P::lim, v, C::log.size(), drawn == C::x);
        endmodule
    )";
    CHECK(run_capture(src) == "10 11 10 3 1\n");
}

// A constraint block is bound the way a method body is, so it may reference a property
// declared later in the class (LRM 8.6, 18.5).
TEST_CASE("a constraint block may reference a property declared later in the class") {
    CHECK(run_capture(R"(
        module m;
            class C;
                constraint q { x > 14; }
                rand bit [3:0] x;
            endclass
            initial begin
                automatic C c = new();
                $display("%0d %0d", c.randomize(), c.x);
            end
        endmodule
    )") == "1 15\n");
}

// LRM 11.4.11, Table 11-2, A.8.3, A.1.10: the second operand of `?:` is a full
// expression, so it accepts `->` even inside a constraint, while a trailing `->`
// after the third operand stays with the constraint parser (or binds looser than
// `?:` outside a constraint).
TEST_CASE("-> inside the second operand of ?: in a constraint (LRM 11.4.11)") {
    using namespace slang::syntax;

    auto parse_constraint_item = [](std::string_view item) {
        std::string src = "class C; rand bit [1:0] a, b, c, d, e, f; constraint k { ";
        src += item;
        src += " } endclass\nmodule t; endmodule\n";
        auto tree = SyntaxTree::fromText(src);
        INFO(src);
        REQUIRE(tree->diagnostics().empty());
        const auto& unit = tree->root().as<CompilationUnitSyntax>();
        REQUIRE(unit.members.size() == 2);
        const auto& cls = unit.members[0]->as<ClassDeclarationSyntax>();
        const auto& con = cls.items.back()->as<ConstraintDeclarationSyntax>();
        REQUIRE(con.block->items.size() == 1);
        return std::pair{ std::move(tree), con.block->items[0] };
    };

    SUBCASE("second operand holds ->") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 -> c==1 : d==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& cond = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        CHECK((cond.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((cond.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("nested ?: in second operand holds ->") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 ? c==1 -> d==1 : e==1 : f==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& outer = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        REQUIRE((outer.left->kind == SyntaxKind::ConditionalExpression));
        const auto& inner = outer.left->as<ConditionalExpressionSyntax>();
        CHECK((inner.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((inner.right->kind == SyntaxKind::EqualityExpression));
        CHECK((outer.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("nested ?: in second operand followed by ->") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 ? c==1 : d==1 -> e==1 : f==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& outer = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        REQUIRE((outer.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((outer.left->as<BinaryExpressionSyntax>().left->kind == SyntaxKind::ConditionalExpression));
        CHECK((outer.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("-> outside ?: stays an implication constraint") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 : c==1 -> d==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& imp = item->as<ImplicationConstraintSyntax>();
        CHECK((imp.left->kind == SyntaxKind::ConditionalExpression));
        CHECK((imp.constraints->kind == SyntaxKind::ExpressionConstraint));
    }

    SUBCASE("nested ?: in third operand holds -> in its second operand") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 : c==1 ? d==1 -> e==1 : f==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& outer = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        REQUIRE((outer.right->kind == SyntaxKind::ConditionalExpression));
        const auto& inner = outer.right->as<ConditionalExpressionSyntax>();
        CHECK((inner.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((inner.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("nested ?: in third operand followed by -> stays an implication constraint") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 : c==1 ? d==1 : e==1 -> f==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& imp = item->as<ImplicationConstraintSyntax>();
        REQUIRE((imp.left->kind == SyntaxKind::ConditionalExpression));
        CHECK((imp.left->as<ConditionalExpressionSyntax>().right->kind == SyntaxKind::ConditionalExpression));
    }

    SUBCASE("-> in second operand and outside ?:") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 -> c==1 : d==1 -> e==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& imp = item->as<ImplicationConstraintSyntax>();
        REQUIRE((imp.left->kind == SyntaxKind::ConditionalExpression));
        CHECK((imp.left->as<ConditionalExpressionSyntax>().left->kind == SyntaxKind::LogicalImplicationExpression));
    }

    SUBCASE("?: with -> inside an implication constraint body") {
        auto [tree, item] = parse_constraint_item("a==1 -> b==1 ? c==1 -> d==1 : e==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& rhs = item->as<ImplicationConstraintSyntax>().constraints->as<ExpressionConstraintSyntax>();
        REQUIRE((rhs.expr->kind == SyntaxKind::ConditionalExpression));
        CHECK((rhs.expr->as<ConditionalExpressionSyntax>().left->kind == SyntaxKind::LogicalImplicationExpression));
    }

    SUBCASE("same expression in an if with an event trigger statement") {
        constexpr std::string_view src  = R"(
            module t;
                event e;
                bit a, b, c, d;
                initial begin
                    if (a == 1 ? b == 1 -> c == 1 : d == 1)
                        -> e;
                end
            endmodule
        )";
        auto                       tree = SyntaxTree::fromText(src);
        REQUIRE(tree->diagnostics().empty());
        const auto& mod  = tree->root().as<ModuleDeclarationSyntax>();
        const auto& init = mod.members[2]->as<ProceduralBlockSyntax>();
        const auto& seq  = init.statement->as<BlockStatementSyntax>();
        const auto& stmt = seq.items[0]->as<ConditionalStatementSyntax>();
        const auto& pred = stmt.predicate->conditions[0]->as<ConditionalPatternSyntax>();
        REQUIRE((pred.expr->kind == SyntaxKind::ConditionalExpression));
        CHECK((pred.expr->as<ConditionalExpressionSyntax>().left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((stmt.statement->kind == SyntaxKind::BlockingEventTriggerStatement));
    }

    SUBCASE("<-> in second operand still parses") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 <-> c==1 : d==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& cond = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        CHECK((cond.left->kind == SyntaxKind::LogicalEquivalenceExpression));
    }
}

// A rand property of a type step 1 cannot draw (LRM 18.3 / 18.4), one case per kind,
// is refused at the property, naming the property and its type.
TEST_CASE("rand properties of an undrawable type are refused at the property") {
    const char* const decls[] = {
        "rand real r;", "rand real q[];", "rand real q[$][2];", "rand int q[string];", "rand struct { rand real r; } s;",
    };
    for (const char* decl : decls) {
        CAPTURE(decl);
        const std::string err = reject(std::string("module m;\n  class C;\n    ") + decl +
                                       "\n  endclass\n  initial begin automatic C c = new(); end\nendmodule\n");
        CHECK(err.find("rand property") != std::string::npos);
        CHECK(err.find("is not supported") != std::string::npos);
        CHECK(err.find(":3:") != std::string::npos);
    }
}

// A class with a refused constraint first reached from a class method built only for the
// method table (here `A.f`, virtual) is refused by the stub rule, not by an error: the method
// compiles to a warning and dies at run time if called. Pins today's behaviour until
// the stub rule is removed (#147).
TEST_CASE("a refused constraint reached inside a stubbed method is a warning and a run-time fatal") {
    const LowerResult r = lower_text(R"(
        module m;
            class C;
                randc bit [3:0] x;
                constraint k { x > 4; }
            endclass
            class A;
                virtual function void f();
                    C c = new();
                    void'(c.randomize());
                endfunction
            endclass
            initial begin automatic A a = new(); end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(r.diagnostic_text().find("a constraint on a randc variable is not supported") != std::string::npos);
}

// The remaining legal-but-unimplemented rand surface, each loud and each carrying
// a TODO at its guard.
TEST_CASE("unimplemented rand forms are refused, each by its own message") {
    CHECK(reject(R"(
        module m;
            class C;
                randc bit [32:0] x;
            endclass
            initial begin automatic C c = new(); void'(c.randomize()); end
        endmodule
    )")
            .find("randc wider than 32 bits is not supported") != std::string::npos);
}

// LRM 18.13.4 / 18.13.5 on an object: a state captured and restored replays the same
// draws, an object seeded alike draws alike, and the string is the 64 hex digits the
// process form gives. Also through a base handle to a derived class. Oracle: the LRM
// contract (the string's format is implementation-defined); iverilog 13 has no classes
// with randomize.
TEST_CASE("object randstate round-trips") {
    constexpr std::string_view src = R"(
        module m;
            class C; rand bit [31:0] v; endclass
            class D extends C; rand bit [7:0] w; endclass
            initial begin
                C c = new();
                C b;
                D d = new();
                string s, t;
                bit [31:0] x, y, z;
                s = c.get_randstate();
                void'(c.randomize()); x = c.v;
                c.set_randstate(s);
                void'(c.randomize()); y = c.v;
                b = d;
                t = b.get_randstate();
                void'(b.randomize()); z = d.v;
                b.set_randstate(t);
                void'(b.randomize());
                $display("%0d %0d %0d", s.len(), x == y, z == d.v);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "64 1 1\n");
}

// An object owns a generator iff its class can be the receiver of randomize, srandom,
// get_randstate or set_randstate (docs/LRM_NOTES.md note 63), rand property or not. So the
// pair works on a class with no rand member, srandom seeds it reproducibly, and it works
// through a base handle to a derived object. Oracle: LRM 18.13.3-18.13.5, 18.14.
TEST_CASE("object randstate and srandom on a class with no rand property") {
    constexpr std::string_view src = R"(
        module m;
            class B; int x; endclass
            class D extends B; int y; endclass
            initial begin
                B b = new();
                D d = new();
                B h;
                string s, t, u, v;
                b.srandom(5); s = b.get_randstate();
                b.srandom(9); t = b.get_randstate();
                b.srandom(5); u = b.get_randstate();
                b.set_randstate(t); v = b.get_randstate();
                h = d;
                h.srandom(3); s = h.get_randstate();
                d.srandom(7); d.srandom(3); t = d.get_randstate();
                h.srandom(4); h.set_randstate(t);
                $display("%0d %0d %0d %0d", u.len(), v == b.get_randstate(), s == t, h.get_randstate() == t);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "64 1 1 1\n");
}

// A class nothing calls randomize / srandom / get_randstate / set_randstate on keeps no
// generator and draws nothing from the creating thread at `new`; one that is used that way
// draws exactly one value (docs/design/constrained-randomization.md section 9.1).
TEST_CASE("only a class used for randomization draws from the creating thread at new") {
    constexpr std::string_view src = R"(
        module m;
            class Free; int x; endclass
            class Used; int x; endclass
            initial begin
                Free f;
                Used u;
                int a, b, c, r;
                r = $urandom(11); a = $urandom;
                r = $urandom(11); f = new(); b = $urandom;
                r = $urandom(11); u = new(); u.srandom(1); c = $urandom;
                $display("%0d %0d", a == b, a == c);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 0\n");
}

// LRM 18.8: the nonvoid query form of rand_mode() only accepts singular variables.
TEST_CASE("rand_mode() query rejects non-singular variables (LRM 18.8)") {
    const LowerResult arr = lower_text(R"(
        class C; rand bit [3:0] a [2]; endclass
        module top;
            C p = new;
            initial $display("%0d", p.a.rand_mode());
        endmodule
    )");
    CHECK_FALSE(arr.ok);
    CHECK_MESSAGE(arr.diagnostic_text().find("singular") != std::string::npos, arr.diagnostic_text());
    CHECK_MESSAGE(arr.diagnostic_text().find("unsupported-construct") == std::string::npos, arr.diagnostic_text());

    const LowerResult sarr = lower_text(R"(
        class C; static rand bit [3:0] a [2]; endclass
        module top;
            initial $display("%0d", C::a.rand_mode());
        endmodule
    )");
    CHECK_FALSE(sarr.ok);
    CHECK_MESSAGE(sarr.diagnostic_text().find("singular") != std::string::npos, sarr.diagnostic_text());

    CHECK(run_capture(R"(
        class C;
            rand bit [3:0] a [2];
            rand bit [3:0] x;
        endclass
        module top;
            C p = new;
            initial begin
                p.a.rand_mode(0);
                p.x.rand_mode(0);
                $display("%0d", p.x.rand_mode());
            end
        endmodule
    )") == "0\n");
}
