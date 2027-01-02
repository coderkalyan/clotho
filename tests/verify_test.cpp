#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Lower.h"
#include "hir/Builder.h"
#include "ir/Builder.h"
#include "ir/InternPool.h"
#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/Typing.h"
#include "ir/Verify.h"

using namespace clotho::ir;

// The IR verifier on small hand-built modules: for each rule, one body that
// satisfies it and one that breaks it. Built by hand because the frontend does
// not (and must not be relied on to) emit the violating shapes on purpose.
namespace {

constexpr SourceLoc kLoc{ 1 };

Ref vec(InternPool& pool, bool four, uint32_t width) {
    return pool.put(Type{ .kind    = Type::Kind::PackedArray,
                          .element = four ? pool.logic_type : pool.bit_type,
                          .left    = static_cast<int32_t>(width - 1),
                          .right   = 0 });
}

// A module with one initial process under construction.
struct Body {
    Module  m;
    Builder b{ m };

    Ref bits(uint32_t width) {
        return vec(m.pool, false, width);
    }
    Ref logic(uint32_t width) {
        return vec(m.pool, true, width);
    }
    Index konst(Ref type, uint64_t v = 1) {
        return b.constant(m.pool.put_int(type, v), kLoc);
    }
    Place signal(Ref type) {
        return b.signal(m.add_signal({ .name = "s", .type = type }), kLoc);
    }

    std::vector<Violation> verified() {
        m.add_process(Process{ .activation = Activation::Initial, .ir = b.finish() });
        return verify(m);
    }
};

size_t count(const std::vector<Violation>& v, Rule rule) {
    size_t n = 0;
    for (const Violation& x : v) {
        n += x.rule == rule ? 1 : 0;
    }
    return n;
}

// Exactly one violation, of `rule`.
void only(const std::vector<Violation>& v, Rule rule) {
    REQUIRE(v.size() == 1);
    CHECK(std::string(rule_name(v[0].rule)) == rule_name(rule));
}

// A function `f(formal) -> ret` whose body is built by `fill` over its own builder.
template<typename Fill>
FunctionId add_function(Module& m, Ref ret, std::vector<Ref> formals, Fill fill) {
    const FunctionId id = m.reserve_function(ret);
    Builder          fb(m);
    Function         f;
    f.name        = "f";
    f.return_type = ret;
    f.param_types = std::move(formals);
    fill(fb);
    f.ir = fb.finish();
    m.set_function(id, std::move(f));
    return id;
}

} // namespace

TEST_CASE("verify: a well-typed binary operator is clean") {
    Body      t;
    const Ref u8 = t.bits(8);
    t.b.binary(Inst::Tag::Add, t.konst(u8), t.konst(u8), kLoc);
    t.b.binary(Inst::Tag::ULt, t.konst(u8), t.konst(u8), kLoc);
    t.b.binary(Inst::Tag::CaseEq, t.konst(u8), t.konst(u8), kLoc);
    CHECK(t.verified().empty());
}

TEST_CASE("verify: operand width") {
    Body t;
    t.b.binary(Inst::Tag::Sub, t.konst(t.bits(8)), t.konst(t.bits(4)), kLoc);
    const auto v = t.verified();
    only(v, Rule::OperandWidth);
    CHECK(v[0].tag == Inst::Tag::Sub);
    CHECK(v[0].types[0].width == 8);
    CHECK(v[0].types[1].width == 4);
    CHECK(v[0].loc == kLoc);
}

TEST_CASE("verify: operand width on a case-equality, which the backend would pad") {
    Body t;
    t.b.binary(Inst::Tag::WildEq, t.konst(t.logic(8)), t.konst(t.logic(4)), kLoc);
    only(t.verified(), Rule::OperandWidth);
}

TEST_CASE("verify: operand domain") {
    Body t;
    t.b.binary(Inst::Tag::Band, t.konst(t.logic(8)), t.konst(t.bits(8)), kLoc);
    only(t.verified(), Rule::OperandDomain);
}

TEST_CASE("verify: an integer operator rejects a real operand") {
    Body t;
    t.b.binary(
      Inst::Tag::Add, t.b.constant(t.m.pool.put_real(t.m.pool.real_type, 1.0), kLoc), t.konst(t.bits(64)), kLoc);
    only(t.verified(), Rule::OperandKind);
}

TEST_CASE("verify: a shift amount is self-determined but cannot widen the domain") {
    Body ok;
    // Any width, sign and (when the operand is 4-state) domain of amount.
    ok.b.binary(Inst::Tag::Sll, ok.konst(ok.bits(8)), ok.konst(ok.bits(3)), kLoc);
    ok.b.binary(Inst::Tag::Sra, ok.konst(ok.logic(8)), ok.konst(ok.logic(5)), kLoc);
    CHECK(ok.verified().empty());

    Body t;
    t.b.binary(Inst::Tag::Srl, t.konst(t.bits(8)), t.konst(t.logic(3)), kLoc);
    only(t.verified(), Rule::ShiftResult);
}

TEST_CASE("verify: select arms") {
    Body      ok;
    const Ref u8 = ok.bits(8);
    ok.b.select(ok.konst(ok.m.pool.bit_type), ok.konst(u8), ok.konst(u8), kLoc);
    CHECK(ok.verified().empty());

    Body        t;
    const Index c = t.konst(t.m.pool.bit_type);
    t.b.select(c, t.konst(t.bits(8)), t.konst(t.bits(4)), kLoc);
    t.b.select(c, t.konst(t.bits(8)), t.konst(t.logic(8)), kLoc);
    const auto v = t.verified();
    CHECK(count(v, Rule::SelectArmWidth) == 1);
    CHECK(count(v, Rule::SelectArmDomain) == 1);
    CHECK(v.size() == 2);
}

TEST_CASE("verify: a lazy select's arms are checked like an eager one's") {
    Body        t;
    const Index pred = t.konst(t.m.pool.bit_type);
    t.b.open_region();
    const Index tv = t.konst(t.logic(8));
    const auto  tr = t.b.close_region();
    t.b.open_region();
    const Index ev = t.konst(t.bits(8));
    const auto  er = t.b.close_region();
    t.b.select_lazy(pred, tr, tv, er, ev, kLoc);
    const auto v = t.verified();
    only(v, Rule::SelectArmDomain);
    CHECK(v[0].tag == Inst::Tag::SelectLazy);
}

TEST_CASE("verify: predicates are one bit") {
    Body t;
    t.b.open_region();
    const auto r = t.b.close_region();
    t.b.cond(t.konst(t.bits(8)), r, r, kLoc);
    only(t.verified(), Rule::PredicateWidth);

    Body ok;
    ok.b.open_region();
    const auto r2 = ok.b.close_region();
    ok.b.cond(ok.konst(ok.m.pool.logic_type), r2, r2, kLoc);
    CHECK(ok.verified().empty());
}

TEST_CASE("verify: store width and domain are separate records") {
    Body      ok;
    const Ref u8 = ok.bits(8);
    ok.b.write(ok.signal(u8), ok.konst(u8), kLoc);
    CHECK(ok.verified().empty());

    Body w;
    w.b.write(w.signal(w.bits(8)), w.konst(w.bits(4)), kLoc, WriteWhen::Nba);
    only(w.verified(), Rule::StoreWidth);

    Body d;
    d.b.write(d.signal(d.bits(8)), d.konst(d.logic(8)), kLoc);
    const auto v = d.verified();
    only(v, Rule::StoreDomain);
    CHECK(is_record(v[0].rule));
}

TEST_CASE("verify: a store to a part select compares against the select's width") {
    Body        t;
    const Place base = t.signal(t.bits(8));
    const Place part = t.b.part_select(base, 3, 0, kLoc);
    t.b.write(part, t.konst(t.bits(4)), kLoc);
    CHECK(t.verified().empty());

    Body        bad;
    const Place base2 = bad.signal(bad.bits(8));
    const Place part2 = bad.b.part_select(base2, 3, 0, kLoc);
    bad.b.write(part2, bad.konst(bad.bits(8)), kLoc);
    only(bad.verified(), Rule::StoreWidth);
}

TEST_CASE("verify: a conversion has the shape its opcode names") {
    Body      ok;
    const Ref u4 = ok.bits(4);
    const Ref u8 = ok.bits(8);
    const Ref l4 = ok.logic(4);
    const Ref l8 = ok.logic(8);
    ok.b.zext(ok.konst(u4), u8, kLoc);
    ok.b.sext(ok.konst(l4), l8, kLoc);
    ok.b.trunc(ok.konst(u8), u4, kLoc);
    ok.b.to_four(ok.konst(u4), l4, kLoc);
    ok.b.to_two(ok.konst(l4), u4, kLoc);
    CHECK(ok.verified().empty());

    Body      bad;
    const Ref bu4 = bad.bits(4);
    const Ref bu8 = bad.bits(8);
    const Ref bl8 = bad.logic(8);
    bad.b.zext(bad.konst(bu4), bu4, kLoc);    // not wider
    bad.b.trunc(bad.konst(bu4), bu8, kLoc);   // not narrower
    bad.b.sext(bad.konst(bu4), bl8, kLoc);    // changes the domain
    bad.b.to_four(bad.konst(bu4), bu8, kLoc); // changes the width
    bad.b.to_two(bad.konst(bu4), bu4, kLoc);  // already 2-state
    const auto v = bad.verified();
    CHECK(count(v, Rule::ConvertShape) == 5);
    CHECK(v.size() == 5);
}

TEST_CASE("verify: convert() emits the conversions in order and nothing for a no-op") {
    Body        t;
    const Ref   s4 = t.logic(4);
    const Index v  = t.konst(s4);
    CHECK(t.b.convert(v, s4, true, kLoc) == v);
    const Index wide = t.b.convert(v, t.bits(8), true, kLoc); // to_two, then sext
    CHECK(t.b.type_of(wide) == ValueType{ 8, false });
    CHECK(t.b.type_of(t.b.convert(v, t.logic(8), false, kLoc)) == ValueType{ 8, true });
    CHECK(t.verified().empty());
}

TEST_CASE("verify: call actuals against formals") {
    Body             t;
    const Ref        u8 = t.bits(8);
    const FunctionId f  = add_function(t.m, u8, { u8 }, [&](Builder& fb) { fb.ret(fb.arg(0, u8, kLoc), kLoc); });

    const auto call = [&](Index actual) {
        const std::array<Operand, 1> args{ actual };
        t.b.call(f, args, kLoc);
    };
    call(t.konst(u8));
    CHECK(t.verified().empty());

    Body             w;
    const Ref        w8 = w.bits(8);
    const FunctionId fw = add_function(w.m, w8, { w8 }, [&](Builder& fb) { fb.ret(fb.arg(0, w8, kLoc), kLoc); });
    const std::array<Operand, 1> narrow{ w.konst(w.bits(4)) };
    const std::array<Operand, 1> four{ w.konst(w.logic(8)) };
    w.b.call(fw, narrow, kLoc);
    w.b.call(fw, four, kLoc);
    const auto v = w.verified();
    CHECK(count(v, Rule::CallArgWidth) == 1);
    CHECK(count(v, Rule::CallArgDomain) == 1);
    CHECK(v.size() == 2);
}

TEST_CASE("verify: a call with the wrong number of actuals") {
    Body             t;
    const Ref        u8 = t.bits(8);
    const FunctionId f  = add_function(t.m, u8, { u8 }, [&](Builder& fb) { fb.ret(fb.arg(0, u8, kLoc), kLoc); });
    t.b.call(f, {}, kLoc);
    const auto v = t.verified();
    only(v, Rule::CallArity);
    CHECK(v[0].types[0].width == 0);
    CHECK(v[0].types[1].width == 1);
}

TEST_CASE("verify: an Arg and a Ret against the function's signature") {
    Body      t;
    const Ref u8 = t.bits(8);
    add_function(t.m, u8, { u8 }, [&](Builder& fb) {
        // The formal is bit [7:0]; the body reads it as logic [7:0] and returns logic [3:0].
        fb.arg(0, t.logic(8), kLoc);
        fb.ret(fb.constant(t.m.pool.put_int(t.logic(4), 0), kLoc), kLoc);
    });
    const auto v = t.verified();
    CHECK(count(v, Rule::ArgType) == 1);
    CHECK(count(v, Rule::RetWidth) == 1);
    CHECK(count(v, Rule::RetDomain) == 1);
    CHECK(v.size() == 3);
    for (const Violation& x : v) {
        CHECK(x.site.kind == Site::Kind::Function);
    }
}

TEST_CASE("verify: the typing is the backend's: a signal reports its slot's leaf") {
    Body t;
    // A 4-state memory element: the value type is the element's, not the array's.
    const Ref elem = t.logic(8);
    const Ref mem  = t.m.pool.put(Type{ .kind = Type::Kind::UnpackedArray, .element = elem, .left = 0, .right = 3 });
    t.signal(mem);
    const Ir   ir    = t.b.finish();
    const auto types = value_types(t.m, ir);
    REQUIRE(types.size() == 1);
    CHECK(types[0].width == 8);
    CHECK(types[0].four_state);
}

TEST_CASE("verify: a violation formats with its rule, site, instruction, tag and types") {
    Body t;
    t.b.binary(Inst::Tag::Add, t.konst(t.bits(8)), t.konst(t.logic(8)), kLoc);
    const auto v = t.verified();
    REQUIRE(v.size() == 1);
    const auto at = [](SourceSpan) { return SourceText{ .where = "x.sv:3:4" }; };
    CHECK(format(t.m, v[0], at) == "ir-verify: operand-domain: process 0 %2 add(bit[8], logic[8]) at x.sv:3:4");
    CHECK(format(t.m, v[0]).find(" at ") == std::string::npos);
}

TEST_CASE("verify: a DPI open-array formal is a phantom slot, not a value to compare") {
    Body             t;
    const Ref        i32 = t.bits(32);
    const FunctionId f   = t.m.reserve_function(i32);
    Function         g;
    g.name           = "oa";
    g.return_type    = i32;
    g.param_types    = { i32 };
    g.is_dpi         = true;
    g.dpi_arg_ctypes = { DpiCType::OpenArray };
    t.m.set_function(f, std::move(g));
    // The actual is the array lvalue itself: a dynamic array's slot reports 1 bit.
    const Ref                  dyn = t.m.pool.put(Type{ .kind = Type::Kind::DynArray, .element = i32 });
    const std::array<Operand, 1> args{ t.signal(dyn) };
    t.b.call(f, args, kLoc);
    CHECK(t.verified().empty());
}

// A body still being built is typed by the function that types a finished one,
// instruction by instruction, so the frontend sees the types the backend will.
TEST_CASE("typing: Builder::type_of is value_types of the body so far") {
    Body        t;
    const Ref   u8   = t.bits(8);
    const Ref   l4   = t.logic(4);
    const Index a    = t.konst(u8, 3);
    const Index sum  = t.b.binary(Inst::Tag::Add, a, a, kLoc);
    const Index four = t.konst(l4, 2);
    // A concat decodes its operand run from the extra table the builder is still
    // appending to.
    const std::array<Index, 2> parts{ sum, four };
    const Index                cat = t.b.concat(parts, kLoc);

    CHECK(t.b.type_of(a) == ValueType{ 8, false });
    CHECK(t.b.type_of(sum) == ValueType{ 8, false });
    CHECK(t.b.type_of(cat) == ValueType{ 12, true });

    // What the builder said is what the finished body is typed as.
    const std::vector<ValueType> seen{ t.b.type_of(a), t.b.type_of(sum), t.b.type_of(four), t.b.type_of(cat) };
    const Ir                     ir    = t.b.finish();
    const std::vector<ValueType> after = value_types(t.m, ir);
    REQUIRE(after.size() == seen.size());
    for (size_t k = 0; k < seen.size(); ++k) {
        CHECK(after[k] == seen[k]);
    }
}

TEST_CASE("typing: a call to a function reserved but not yet built has its declared return type") {
    Body             t;
    const Ref        i16 = t.bits(16);
    const FunctionId f   = t.m.reserve_function(i16);
    const Index      c   = as_value(t.b.call(f, {}, kLoc));
    CHECK(t.b.type_of(c) == ValueType{ 16, false });
}

TEST_CASE("typing: rolling back the builder drops the types of the discarded instructions") {
    Body                             t;
    clotho::hir::Builder             b(t.m);
    const clotho::hir::Builder::Mark mark = b.mark();
    const Index                      c1   = b.constant(t.m.pool.put_int(t.bits(8), 1), kLoc);
    CHECK(b.type_of(c1) == ValueType{ 8, false });
    b.rollback(mark);
    // The next instruction reuses c1's index with a different type.
    const Index c2 = b.constant(t.m.pool.put_int(t.logic(8), 1), kLoc);
    CHECK(c2 == c1);
    CHECK(b.type_of(c2) == ValueType{ 8, true });
}

// The shapes the frontend once delivered in a domain the language did not give them
// (each was a store-domain or operand-domain finding): the verifier is part of the
// test suite's contract with the frontend, whatever the build's assertions do.
TEST_CASE("verify: lowered designs satisfy the typing rules") {
    const char* const designs[] = {
        // A 2-state member of a 4-state packed struct is stored in the struct's domain.
        "module m; typedef struct packed { logic [3:0] a; bit [7:0] b; } s_t; s_t x;\n"
        "  initial begin x.b = 8'hAB; x.b <= x.b + 8'd1; end endmodule\n",
        // System function results and the $random seed writeback land in their types.
        "module m; integer seed, x, n, fd; string msg;\n"
        "  initial begin seed = 1; x = $random(seed); n = $ferror(fd, msg); end endmodule\n",
        // A builtin method's return value.
        "module m; semaphore s; int r; initial begin s = new; r = s.try_get(1); end endmodule\n",
        // The ambiguous-condition arm of an aggregate conditional.
        "module m; typedef struct { int a; byte b; } st; st x, y, v; logic c;\n"
        "  initial begin c = 1'bx; v = c ? x : y; end endmodule\n",
        // The sort comparator's unknown tests over a 4-state key.
        "module m; logic [7:0] q[$]; initial begin q.push_back(8'bx); q.sort(); end endmodule\n",
        // wait_order's failure flag.
        "module m; event a, b; bit ok;\n"
        "  initial begin wait_order(a, b) ok = 1; else ok = 0; end endmodule\n",
        // Signed and unsigned operands meeting in one expression.
        "module m; logic signed [3:0] s; logic [7:0] u; int i; bit [15:0] r;\n"
        "  initial begin r = u + s; r = s * i; i = (u < s) ? i : -i; end endmodule\n",
    };
    for (const char* const src : designs) {
        const clotho::LowerResult r = clotho::lower_text(src);
        REQUIRE(r.module != nullptr);
        const std::vector<Violation> found = verify(*r.module);
        for (const Violation& v : found) {
            MESSAGE(format(*r.module, v));
        }
        CHECK(found.empty());
    }
}

// compute_type asserts on a ty::custom opcode it has no case for. This design holds every
// one of them, so a row added without a case fails here rather than in a user's design.
TEST_CASE("typing: every custom opcode is typed") {
    const clotho::LowerResult r = clotho::lower_text(R"(
        interface bus_if; logic [7:0] data; endinterface
        module m;
          typedef struct { int a; byte b; } st;
          class c; virtual function int get(); return 0; endfunction endclass
          class d extends c; endclass
          class r; rand r next; endclass
          wire w; wand wa; wor wo; tri0 t0; wire ws;
          assign w = 1'b0, w = 1'b1, wa = 1'b0, wa = 1'b1, wo = 1'b0, wo = 1'b1, t0 = 1'bz;
          assign (strong0, weak1) ws = 1'b0;
          assign (weak0, strong1) ws = 1'b1;
          bus_if bus();
          virtual bus_if vif;
          logic [7:0] v, mem[0:3], sl[0:1];
          logic b;
          int i, q[$], aa[int];
          st x, y;
          c obj;
          r robj = new;
          string s;
          process p;
          covergroup cg; coverpoint v; endgroup
          cg g = new;
          function int f(int a); return a; endfunction
          initial begin
            vif = bus;
            vif.data = v;
            obj = d::new;
            obj = new;
            i = f(1) + obj.get();
            b = v[i];
            v[3:0] = v[7:4];
            v[i +: 2] = 2'b01;
            mem[i] = v;
            sl = mem[0:1];
            x.a = 1;
            i = q.pop_back() + q.pop_front();
            aa = '{default: 1};
            i = aa[3];
            p = process::self();
            i = robj.randomize();
            i = $rtoi(g.get_coverage());
            b = i ? v[0] : v[1];
            b = (i != 0) && (i++ != 0);
            b = x == y;
            b = v inside {1, 2};
            v = {v[3:0], v[7:4]};
            v = {2{v[3:0]}};
            i = s.getc(0);
            b = w & wa & wo & t0 & ws; // a net nothing reads is not resolved
          end
        endmodule
    )");
    REQUIRE(r.module != nullptr);
    std::array<bool, std::size(opcode_table)> seen{};
    const auto                                mark = [&](const Ir& ir) {
        for (size_t k = 0; k < ir.inst_count(); ++k) {
            seen[static_cast<size_t>(ir.tag(static_cast<Index>(k)))] = true;
        }
    };
    for (const Process& p : r.module->processes()) {
        mark(p.ir);
    }
    for (size_t f = 0; f < r.module->function_count(); ++f) {
        mark(r.module->function(static_cast<FunctionId>(f)).ir);
    }
    for (size_t t = 0; t < seen.size(); ++t) {
        if (opcode_table[t].result == ty::custom) {
            INFO(std::string(opcode_table[t].name));
            CHECK(seen[t]);
        }
    }
    CHECK(verify(*r.module).empty()); // types every instruction
}

TEST_CASE("verify: an override mark names a write and lvalues of signals before it") {
    Body        t;
    const Ref   u32   = t.bits(32);
    const Place state = t.signal(u32);
    const Index k     = t.konst(u32);
    const Index st    = t.b.write(state, k, kLoc, {}, WriteBy::Override);
    t.b.mark_override(st, OverrideKind::ForceState);
    const Place dst = t.signal(u32);
    const Index ap  = t.b.write(dst, k, kLoc, {}, WriteBy::Override);
    t.b.mark_override(ap, OverrideKind::ForceApply, state);
    const Place val = t.signal(u32);
    const Index rs  = t.b.write(dst, k, kLoc, {}, WriteBy::Override);
    t.b.mark_override(rs, OverrideKind::Resolve, state, val);
    CHECK(t.verified().empty());
}

TEST_CASE("verify: an override mark of a non-write, or naming a later or missing lvalue, is reported") {
    Body        t;
    const Ref   u32 = t.bits(32);
    const Place s   = t.signal(u32);
    const Index k   = t.konst(u32);
    const Index ld  = t.b.load(s, kLoc);
    t.b.mark_override(ld, OverrideKind::ForceState);
    const Index st = t.b.write(s, k, kLoc, {}, WriteBy::Override);
    t.b.mark_override(st, OverrideKind::ForceApply);
    const Index st2 = t.b.write(s, k, kLoc, {}, WriteBy::Override);
    t.b.mark_override(st2, OverrideKind::ForceApply, t.signal(u32));
    // A marked write that a force could hold.
    const Index held = t.b.write(s, k, kLoc);
    t.b.mark_override(held, OverrideKind::ForceState);
    const auto v = t.verified();
    CHECK(count(v, Rule::OverrideMark) == 4);
}

TEST_CASE("verify: a value of an attempt body used outside it") {
    Body      t;
    const Ref u8    = t.bits(8);
    Index     inner = kNoIndex;
    t.b.open_region();
    inner = t.konst(u8);
    t.b.binary(Inst::Tag::Add, inner, inner, kLoc);
    t.b.attempt(t.b.close_region(), kLoc);
    t.b.binary(Inst::Tag::Add, inner, t.konst(u8), kLoc);
    only(t.verified(), Rule::AttemptEscape);
}
