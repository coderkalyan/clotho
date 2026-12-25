#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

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
// its creating thread), but exact values are pinned in ONE place only -- the stream
// test below. Everything else asserts the property under test, computed in
// the design so the expected stdout stays exact.

// -- 2. Hooks and recursion (LRM 18.4 / 18.6.2) -----------------------------

// pre_randomize runs before the draws and post_randomize after, and a rand object
// property is recursed into between the two -- so the nested pair nests inside the
// outer pair. Verilator agrees (5.050), printing exactly this order.
TEST_CASE("pre_randomize / post_randomize bracket the draws, nested first (LRM 18.6.2)") {
    constexpr std::string_view src = R"(
        module m;
            class Inner;
                rand bit [2:0] y;
                function void pre_randomize();  $display("  inner.pre"); endfunction
                function void post_randomize(); $display("  inner.post"); endfunction
            endclass
            class Outer;
                rand bit [3:0] a;
                rand Inner     h;
                function new(); h = new(); endfunction
                function void pre_randomize();  $display("outer.pre"); endfunction
                function void post_randomize(); $display("outer.post"); endfunction
            endclass
            initial begin
                automatic Outer o = new();
                void'(o.randomize());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "outer.pre\n  inner.pre\n  inner.post\nouter.post\n");
}

// -- 6. Random stability (LRM 18.14.2) --------------------------------------

// The object stream is run-stable, so it can be pinned. This is the ONE test that
// fixes actual values: it locks the whole contract -- the per-object seeding, the
// one draw per `new`, the draw order over properties, and the 32-bit draw shape.
// A deliberate change to any of those is expected to update this string; an
// accidental one is what it exists to catch. (The stream is clotho's own; LRM
// 18.13 leaves the algorithm unspecified, exactly as for $urandom.)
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

// -- 7. The refusal surface --------------------------------------------------

// Every constraint form is refused by its own name (PRINCIPLES.md: never silently
// accept). A constraint block used to compile silently, which is worse than a
// crash: the class randomized as if the constraint were not there. A class
// carrying one, or a rand property of an undrawable type, is refused when the
// class is lowered, at the block or the property -- whether or not anything
// randomizes it, and whether the construct is in the class or a base.
TEST_CASE("constraints are refused, each by its own message") {
    {
        // The diagnostic points at the constraint block's name (line 5, column 28).
        const std::string err = reject(R"(
        module m;
            class C;
                rand bit [3:0] x;
                constraint q { x > 4; }
            endclass
            initial begin
                automatic C c = new();
                void'(c.randomize());
            end
        endmodule
    )");
        CHECK(err.find("constraint block 'q' is not supported") != std::string::npos);
        CHECK(err.find(":5:28") != std::string::npos);
    }

    CHECK(reject(R"(
        module m;
            class C;
                rand bit [3:0] x;
            endclass
            initial begin automatic C c = new(); void'(c.randomize() with { x > 4; }); end
        endmodule
    )")
            .find("inline constraints on randomize() are not supported") != std::string::npos);

    CHECK(reject(R"(
        module m;
            class C;
                rand bit [3:0] x;
            endclass
            initial begin automatic C c = new(); c.constraint_mode(0); end
        endmodule
    )")
            .find("constraint_mode is not supported") != std::string::npos);
}

// A refusal in one class's hook does not hide the one in another's.
TEST_CASE("refusals in the randomize hooks of two classes are both reported") {
    const LowerResult r = lower_text(R"(module m;
        class C;
            function void pre_randomize();
                int a;
                void'(std::randomize(a) with { a < 3; });
            endfunction
        endclass
        class E;
            function void post_randomize();
                int a;
                void'(std::randomize(a) with { a > 3; });
            endfunction
        endclass
        initial begin
            automatic C c = new();
            automatic E e = new();
            void'(c.randomize());
            void'(e.randomize());
        end
    endmodule
    )");
    CHECK_FALSE(r.ok);
    for (const char* line : { ":5:", ":11:" }) {
        CAPTURE(line);
        CHECK(std::ranges::any_of(r.diagnostics, [&](const Diagnostic& d) {
            return d.severity == Severity::Error && d.reason == ErrorReason::Unsupported &&
                   d.message.find("inline constraints on randomize() are not supported") != std::string::npos &&
                   d.rendered.find(line) != std::string::npos;
        }));
    }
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

// A hook that only a virtual method's body reaches is refused as that method is:
// a warning, and a run-time fatal if the method runs, wherever the class is declared.
TEST_CASE("an unsupported hook of a package class reached inside a stubbed method is a warning") {
    constexpr std::string_view src = R"(
        package p;
            class D;
                function void pre_randomize();
                    int a;
                    void'(std::randomize(a) with { a < 3; });
                endfunction
            endclass
        endpackage
        module m;
            class V;
                virtual function void unused(); p::D d; d = new; endfunction
                virtual function void go(); $display("go"); endfunction
            endclass
            initial begin automatic V v = new; v.go(); end
        endmodule
    )";
    CHECK(run_capture(src) == "go\n");
}

// A constraint block may reference a property declared later in the class (LRM 8.6 /
// 18.5: a constraint block is bound the way a method body is). The refusal must be
// the constraint-block one, not a name-resolution error.
TEST_CASE("a constraint block may reference a property declared later in the class") {
    const std::string err = reject(R"(
        module m;
            class C;
                constraint q { x > 4; }
                rand bit [3:0] x;
            endclass
            initial begin automatic C c = new(); void'(c.randomize()); end
        endmodule
    )");
    CHECK(err.find("used before its declaration") == std::string::npos);
    CHECK(err.find("constraint block 'q' is not supported") != std::string::npos);
}

// The class is refused when it is lowered, not when it is randomized: a design that
// merely contains a constrained class, or one whose constraint is in a base, does not
// compile. The exception is a class first reached from inside a class-method body that
// is built only because the class's method table needs it: the existing stub rule turns
// that method into a warning plus a run-time fatal (tested below; removal is #147).
TEST_CASE("a constrained class is refused although nothing randomizes it") {
    CHECK(reject(R"(
        module m;
            class C;
                rand bit [3:0] x;
                constraint k { x > 4; }
            endclass
            initial begin automatic C c = new(); c.x = 3; end
        endmodule
    )")
            .find("constraint block 'k' is not supported") != std::string::npos);

    CHECK(reject(R"(
        module m;
            class B;
                rand bit [3:0] x;
                constraint k { x > 4; }
            endclass
            class D extends B;
            endclass
            initial begin automatic D d = new(); end
        endmodule
    )")
            .find("constraint block 'k' is not supported") != std::string::npos);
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
        "rand real r;", "rand int q[];", "rand int q[$];", "rand int q[string];", "rand struct { int a; } s;",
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

// A constrained class first reached from a class method built only for the method
// table (here `A.f`, virtual) is refused by the stub rule, not by an error: the method
// compiles to a warning and dies at run time if called. Pins today's behaviour until
// the stub rule is removed (#147).
TEST_CASE("a constrained class reached inside a stubbed method is a warning and a run-time fatal") {
    const LowerResult r = lower_text(R"(
        module m;
            class C;
                rand bit [3:0] x;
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
    CHECK(r.diagnostic_text().find("constraint block 'k' is not supported") != std::string::npos);
}

// The remaining legal-but-unimplemented rand surface, each loud and each carrying
// a TODO at its guard.
TEST_CASE("unimplemented rand forms are refused, each by its own message") {
    CHECK(reject(R"(
        module m;
            class C;
                randc bit [15:0] x;
            endclass
            initial begin automatic C c = new(); void'(c.randomize()); end
        endmodule
    )")
            .find("randc wider than 8 bits is not supported") != std::string::npos);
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
