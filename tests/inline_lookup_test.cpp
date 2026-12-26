// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Which variable each name of an inline constraint block is bound to (IEEE 1800-2023
// 18.7), as slang binds it (patches/slang-randomize-inline-lookup.patch).

#include <doctest/doctest.h>

#include <slang/ast/ASTVisitor.h>
#include <slang/ast/Compilation.h>
#include <slang/ast/Constraints.h>
#include <slang/ast/symbols/ClassSymbols.h>
#include <slang/diagnostics/DiagnosticEngine.h>
#include <slang/syntax/SyntaxTree.h>

#include <string>
#include <string_view>
#include <vector>

using namespace slang::ast;

namespace {

// An expression with each name written as it was bound: `object.n` for a member of the
// randomized object, `n` for one of the caller's.
std::string render(const Expression& e, const Symbol* object) {
    switch (e.kind) {
        case ExpressionKind::NamedValue: {
            const Symbol& symbol = e.as<NamedValueExpression>().symbol;
            return &symbol == object ? "object" : std::string(symbol.name);
        }
        case ExpressionKind::MemberAccess: {
            const auto& member = e.as<MemberAccessExpression>();
            std::string out    = render(member.value(), object) + "." + std::string(member.member.name);
            // `super` can name a member that the object's class hides: one that its name
            // does not find there.
            if (const auto* named = member.value().as_if<NamedValueExpression>();
                named && &named->symbol == object) {
                const Symbol* found =
                  named->type->getCanonicalType().as<ClassType>().find(member.member.name);
                while (found != nullptr && found->kind == SymbolKind::TransparentMember) {
                    found = &found->as<TransparentMemberSymbol>().wrapped;
                }
                if (found != &member.member) {
                    out += "@hidden";
                }
            }
            return out;
        }
        case ExpressionKind::ElementSelect: {
            const auto& select = e.as<ElementSelectExpression>();
            return render(select.value(), object) + "[" + render(select.selector(), object) + "]";
        }
        case ExpressionKind::Conversion:
            return render(e.as<ConversionExpression>().operand(), object);
        case ExpressionKind::IntegerLiteral:
            return e.as<IntegerLiteral>().getValue().toString();
        case ExpressionKind::BinaryOp: {
            const auto& op = e.as<BinaryExpression>();
            return render(op.left(), object) + (op.op == BinaryOperator::Equality ? "==" : "?") +
                   render(op.right(), object);
        }
        default:
            return "?";
    }
}

void render(const Constraint& c, const Symbol* object, std::vector<std::string>& out) {
    switch (c.kind) {
        case ConstraintKind::List:
            for (const Constraint* item : c.as<ConstraintList>().list) {
                render(*item, object, out);
            }
            break;
        case ConstraintKind::Expression:
            out.push_back(render(c.as<ExpressionConstraint>().expr, object));
            break;
        case ConstraintKind::Foreach:
            render(c.as<ForeachConstraint>().body, object, out);
            break;
        default:
            out.emplace_back("?");
    }
}

struct Bound {
    std::vector<std::string> items;
    std::string              errors;
};

struct Calls : ASTVisitor<Calls, VisitFlags::AllGood> {
    std::vector<std::string>& out;
    explicit Calls(std::vector<std::string>& out)
      : out(out) {}

    void handle(const CallExpression& call) {
        if (call.isSystemCall()) {
            const auto& info = std::get<1>(call.subroutine).extraInfo;
            if (const auto* randomize = std::get_if<CallExpression::RandomizeCallInfo>(&info);
                randomize && randomize->inlineConstraints) {
                render(*randomize->inlineConstraints, randomize->objectVar, out);
            }
        }
        visitDefault(call);
    }
};

Bound bind(std::string_view source) {
    Compilation compilation;
    compilation.addSyntaxTree(slang::syntax::SyntaxTree::fromText(source));
    Bound bound;
    Calls calls(bound.items);
    compilation.getRoot().visit(calls);
    slang::DiagnosticEngine engine(*compilation.getSourceManager());
    for (const slang::Diagnostic& d : compilation.getAllDiagnostics()) {
        if (d.isError()) {
            bound.errors += engine.formatMessage(d) + "\n";
        }
    }
    return bound;
}

// The items of every inline constraint block of `source`, which must bind.
std::string items(std::string_view source) {
    const Bound bound = bind(source);
    CHECK(bound.errors == "");
    std::string out;
    for (const std::string& item : bound.items) {
        out += out.empty() ? "" : "; ";
        out += item;
    }
    return out;
}

} // namespace

TEST_CASE("inline lookup: the object first, then the caller, told apart for one class") {
    CHECK(items(R"(
        module m;
            class C;
                rand int x, y;
                function int f(C other);
                    return other.randomize() with { x == local::x; y == this.y; };
                endfunction
            endclass
            C c = new;
            int lim, ok;
            initial ok = c.randomize() with { x == lim; y == local::lim; };
        endmodule
    )") == "object.x==x; object.y==object.y; object.x==lim; object.y==lim");
}

TEST_CASE("inline lookup: a loop variable comes before the object's property") {
    CHECK(items(R"(
        module m;
            class C;
                rand int a[2];
                string i;
            endclass
            C c = new;
            int ok;
            initial ok = c.randomize() with { foreach (a[i]) a[i] == i; };
        endmodule
    )") == "object.a[i]==i");
}

TEST_CASE("inline lookup: this and super are the object's wherever the call is") {
    CHECK(items(R"(
        module m;
            class B; rand int x; endclass
            class C extends B; rand int x; endclass
            class Holder; C c = new; endclass
            Holder h = new;
            C list[2];
            int ok;
            initial begin
                ok = h.c.randomize() with { this.x == 1; super.x == 2; };
                ok = list[1].randomize() with { this.super.x == 3; };
            end
        endmodule
    )") == "object.x==1; object.x@hidden==2; object.x@hidden==3");
}

TEST_CASE("inline lookup: a dotted name is the object's only if all of it is there") {
    CHECK(items(R"(
        module m;
            class C;
                rand int x;
                struct { int min; } cfg;
            endclass
            struct { int min; int max; } cfg;
            C c = new;
            int ok;
            initial ok = c.randomize() with { x == cfg.max; x == cfg.min; };
        endmodule
    )") == "object.x==cfg.max; object.x==object.cfg.min");
}

TEST_CASE("inline lookup: a member that the caller may not access is skipped") {
    CHECK(items(R"(
        module m;
            class C;
                rand int x;
                local int n;
                function int f(C o); return o.randomize() with { x == n; }; endfunction
            endclass
            class D extends C; endclass
            D d = new;
            int n, ok;
            initial ok = d.randomize() with { x == n; };
        endmodule
    )") == "object.x==object.n; object.x==n");
    const Bound bound = bind(R"(
        module m;
            class C; rand int x; local int n; endclass
            C c = new;
            int n, ok;
            initial ok = c.randomize() with { x == this.n; };
        endmodule
    )");
    CHECK(bound.errors.find("local") != std::string::npos);
}

TEST_CASE("inline lookup: with a list, only its names are the object's") {
    CHECK(items(R"(
        module m;
            class C; rand int x, y; endclass
            C c = new;
            int y, ok;
            initial ok = c.randomize() with (x, unused) { x == y; this.y == local::y; };
        endmodule
    )") == "object.x==y; object.y==y");
    const Bound bound = bind(R"(
        module m;
            class C; rand int x; endclass
            C c = new;
            int n, ok;
            initial ok = c.randomize() with (x, n) { x == n; };
        endmodule
    )");
    CHECK(bound.errors.find("no member named 'n'") != std::string::npos);
}

TEST_CASE("inline lookup: with an empty list, no name is the object's") {
    CHECK(items(R"(
        module m;
            class C; rand int x; endclass
            C c = new;
            int x, ok;
            initial ok = c.randomize() with () { x == 1; this.x == 2; };
        endmodule
    )") == "x==1; object.x==2");
}

TEST_CASE("inline lookup: local:: in std::randomize names the caller's variable") {
    CHECK(items(R"(
        module m;
            int i = 5, a[3], ok;
            initial ok = std::randomize(a) with { foreach (a[i]) a[i] == local::i; };
        endmodule
    )") == "a[i]==i");
}

TEST_CASE("a member of unique need not be random (LRM 18.5.4)") {
    CHECK(bind(R"(
        module m;
            class C;
                rand bit [3:0] x;
                bit [3:0] taken;
                constraint k { unique { x, taken }; }
            endclass
        endmodule
    )")
            .errors == "");
}
