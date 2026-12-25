// The `attempt` instruction (ir/Opcodes.def): a body in which a failed check gives a FaultKind
// instead of an error. The frontend does not make it yet, so the bodies are built by hand and run
// through the real backend.

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "Capture.h"
#include "ir/Builder.h"
#include "ir/Jit.h"
#include "ir/Module.h"
#include "ir/Printer.h"
#include "ir/SimConfig.h"
#include "ir/Verify.h"

using namespace clotho::ir;

namespace {

constexpr SourceLoc kLoc{ 1 };

// One initial process under construction, its signals and the values it prints.
struct Body {
    Module   m;
    Builder  b{ m };
    Ref      i32  = m.pool.int_type(32, false);
    Ref      i64  = m.pool.int_type(64, false);
    uint32_t next = 0;

    Index num(uint64_t v) {
        return b.constant(m.pool.put_int(i32, v), kLoc);
    }
    Signal var(Ref type) {
        return m.add_signal({ .name = "s" + std::to_string(next++), .type = type });
    }
    Signal var() {
        return var(i32);
    }
    Place at(Signal s) {
        return b.signal(s, kLoc);
    }
    Index get(Signal s) {
        return b.load(at(s), kLoc);
    }
    void set(Signal s, Index value) {
        b.store(at(s), value, kLoc);
    }
    Index op(Inst::Tag tag, Index l, Index r) {
        return b.binary(tag, l, r, kLoc);
    }

    template<class Fill>
    ExtraSlice region(Fill&& fill) {
        b.open_region();
        fill();
        return b.close_region();
    }
    template<class Fill>
    Index attempt(Fill&& fill) {
        return b.attempt(region(fill), kLoc);
    }

    void print(std::initializer_list<Index> values) {
        std::vector<FmtArg> args;
        std::string         fmt;
        for (const Index v : values) {
            args.push_back(FmtArg{ v, /*is_signed=*/true });
            fmt += fmt.empty() ? "%0d" : " %0d";
        }
        b.display(fmt, true, args, kLoc);
    }

    Ref array(Ref element, int32_t size) {
        return m.pool.put(Type{ .kind = Type::Kind::UnpackedArray, .element = element, .left = 0, .right = size - 1 });
    }
    Place elem(Signal a, Ref type, Index i) {
        return b.elem_select(at(a), i, type, kLoc);
    }

    std::string run(const SimulationConfig& config = {}) {
        m.add_process(Process{ .activation = Activation::Initial, .ir = b.finish() });
        CHECK(verify(m).empty());
        return clotho::test::capture_stdout([&] { run_jit(m, nullptr, config); });
    }
};

constexpr uint64_t kNone  = static_cast<uint64_t>(FaultKind::None);
constexpr uint64_t kNull  = static_cast<uint64_t>(FaultKind::NullHandle);
constexpr uint64_t kIndex = static_cast<uint64_t>(FaultKind::Index);
constexpr uint64_t kTag   = static_cast<uint64_t>(FaultKind::TagMismatch);
constexpr uint64_t kSize  = static_cast<uint64_t>(FaultKind::BadSize);

std::string lines(std::initializer_list<std::string> ls) {
    std::string out;
    for (const std::string& l : ls) {
        out += l + "\n";
    }
    return out;
}

std::string kind(uint64_t k) {
    return std::to_string(k);
}

} // namespace

TEST_CASE("attempt: an out-of-range element ends the body and keeps what it stored before") {
    Body         t;
    const Ref    at = t.array(t.i32, 4);
    const Signal a = t.var(at), i = t.var(), x = t.var(), y = t.var(), z = t.var();
    t.set(i, t.num(4));
    const Index run_time = t.attempt([&] {
        t.set(x, t.num(1));
        t.set(y, t.b.load(t.elem(a, at, t.get(i)), kLoc));
        t.set(z, t.num(1));
    });
    const Index constant = t.attempt([&] { t.set(y, t.b.load(t.elem(a, at, t.num(9)), kLoc)); });
    const Index write    = t.attempt([&] {
        t.b.store(t.elem(a, at, t.get(i)), t.num(7), kLoc);
        t.set(z, t.num(1));
    });
    const Index inside   = t.attempt([&] {
        t.b.store(t.elem(a, at, t.num(3)), t.num(5), kLoc);
        t.set(y, t.b.load(t.elem(a, at, t.num(3)), kLoc));
    });
    t.print({ run_time, constant, write, inside });
    t.print({ t.get(x), t.get(y), t.get(z) });
    CHECK(t.run() == lines({ kind(kIndex) + " " + kind(kIndex) + " " + kind(kIndex) + " " + kind(kNone), "1 5 0" }));
}

TEST_CASE("attempt: an unknown index is an index fault") {
    Body         t;
    const Ref    at = t.array(t.i32, 4);
    const Signal a = t.var(at), i = t.var(t.m.pool.int_type(32, true)), y = t.var();
    const Index  k = t.attempt([&] { t.set(y, t.b.load(t.elem(a, at, t.get(i)), kLoc)); });
    t.print({ k });
    CHECK(t.run() == lines({ kind(kIndex) }));
}

TEST_CASE("attempt: a select out of range in whole or in part is an index fault") {
    Body         t;
    const Ref    u8 = t.m.pool.int_type(8, false);
    const Ref    u4 = t.m.pool.int_type(4, false);
    const Ref    u1 = t.m.pool.int_type(1, false);
    const Signal v = t.var(u8), i = t.var(), bit = t.var(u1), nib = t.var(u4);
    t.set(i, t.num(8));
    const Index k_bit       = t.attempt([&] { t.set(bit, t.b.load(t.b.bit_select(t.at(v), t.get(i), kLoc), kLoc)); });
    const Index k_const_bit = t.attempt([&] { t.set(bit, t.b.load(t.b.bit_select(t.at(v), t.num(8), kLoc), kLoc)); });
    // [9:6] overlaps the vector's top two bits.
    const Index k_part = t.attempt([&] { t.set(nib, t.b.load(t.b.part_select(t.at(v), 9, 6, kLoc), kLoc)); });
    const Index k_dyn = t.attempt([&] { t.set(nib, t.b.load(t.b.dyn_part_select(t.at(v), t.num(6), 4, kLoc), kLoc)); });
    const Index k_in  = t.attempt([&] {
        t.set(i, t.num(4));
        t.set(nib, t.b.load(t.b.dyn_part_select(t.at(v), t.get(i), 4, kLoc), kLoc));
        t.set(nib, t.b.load(t.b.part_select(t.at(v), 7, 4, kLoc), kLoc));
        t.set(bit, t.b.load(t.b.bit_select(t.at(v), t.num(7), kLoc), kLoc));
    });
    t.print({ k_bit, k_const_bit, k_part, k_dyn, k_in });
    CHECK(t.run() ==
          lines({ kind(kIndex) + " " + kind(kIndex) + " " + kind(kIndex) + " " + kind(kIndex) + " " + kind(kNone) }));
}

TEST_CASE("attempt: a queue element or method index that does not exist is an index fault") {
    Body         t;
    const Ref    q_ty = t.m.pool.put(Type{ .kind = Type::Kind::Queue, .element = t.i32 });
    const Signal q = t.var(q_ty), y = t.var();
    const Index  k_empty = t.attempt([&] { t.set(y, as_value(t.b.queue_pop(t.at(q), true, q_ty, kLoc))); });
    t.b.queue_push(t.at(q), t.num(3), false, q_ty, kLoc);
    const Index k_elem   = t.attempt([&] { t.set(y, t.b.load(t.b.elem_select(t.at(q), t.num(1), q_ty, kLoc), kLoc)); });
    const Index k_insert = t.attempt([&] {
        t.b.queue_insert(t.at(q), t.num(5), t.num(1), q_ty, kLoc);
        t.set(y, t.num(99));
    });
    const Index k_delete = t.attempt([&] { t.b.queue_delete(t.at(q), t.num(1), q_ty, kLoc); });
    const Index k_in     = t.attempt([&] { t.set(y, t.b.load(t.b.elem_select(t.at(q), t.num(0), q_ty, kLoc), kLoc)); });
    t.print({ k_empty, k_elem, k_insert, k_delete, k_in });
    t.print({ t.get(y), t.b.container_size(t.at(q), kLoc) });
    CHECK(t.run() ==
          lines({ kind(kIndex) + " " + kind(kIndex) + " " + kind(kIndex) + " " + kind(kIndex) + " " + kind(kNone),
                  "3 1" }));
}

TEST_CASE("attempt: an absent associative array entry is a fault unless the user gave a default") {
    Body      t;
    const Ref map =
      t.m.pool.put(Type{ .kind = Type::Kind::Assoc, .element = t.i32, .fields_id = static_cast<uint32_t>(t.i32) });
    const Signal a = t.var(map), d = t.var(map), y = t.var();
    t.b.store(t.b.assoc_select(t.at(a), t.num(1), map, kLoc), t.num(10), kLoc);
    t.b.store(t.b.assoc_default(t.at(d), map, kLoc), t.num(20), kLoc);
    const Index k_absent = t.attempt([&] { t.set(y, t.b.load(t.b.assoc_select(t.at(a), t.num(2), map, kLoc), kLoc)); });
    const Index k_present =
      t.attempt([&] { t.set(y, t.b.load(t.b.assoc_select(t.at(a), t.num(1), map, kLoc), kLoc)); });
    t.print({ k_absent, k_present, t.get(y) });
    const Index k_default =
      t.attempt([&] { t.set(y, t.b.load(t.b.assoc_select(t.at(d), t.num(2), map, kLoc), kLoc)); });
    t.print({ k_default, t.get(y), t.b.container_size(t.at(a), kLoc) });
    CHECK(t.run() == lines({ kind(kIndex) + " " + kind(kNone) + " 10", kind(kNone) + " 20 1" }));
}

TEST_CASE("attempt: a string index past the end is an index fault") {
    Body              t;
    const std::string text = "ab";
    const Ref         ab =
      t.m.pool.put_value(t.m.pool.string_type, std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
    const Ref    byte = t.m.pool.int_type(8, false);
    const Signal s = t.var(t.m.pool.string_type), c = t.var(byte);
    t.set(s, t.b.constant(ab, kLoc));
    const Index k_get = t.attempt([&] { t.set(c, t.op(Inst::Tag::StrGetc, t.get(s), t.num(2))); });
    const Index k_put =
      t.attempt([&] { t.b.str_putc(t.at(s), t.num(5), t.b.constant(t.m.pool.put_int(byte, 'x'), kLoc), kLoc); });
    const Index k_in = t.attempt([&] { t.set(c, t.op(Inst::Tag::StrGetc, t.get(s), t.num(1))); });
    t.print({ k_get, k_put, k_in, t.get(c) });
    CHECK(t.run() == lines({ kind(kIndex) + " " + kind(kIndex) + " " + kind(kNone) + " 98" }));
}

TEST_CASE("attempt: a null class handle is a null fault, also on a virtual call") {
    Body             t;
    const uint32_t   fields = t.m.pool.intern_struct_fields({ { "x", t.i32, 0 } });
    const Ref        cls    = t.m.pool.put(Type{ .kind = Type::Kind::Class, .fields_id = fields });
    const FunctionId method = t.m.reserve_function(t.m.pool.void_type);
    {
        Builder  fb(t.m);
        Function f;
        f.name        = "method";
        f.return_type = t.m.pool.void_type;
        f.param_types = { cls };
        f.arg_dirs    = { ArgDir::In };
        f.local_types = { cls };
        fb.ret_void(kLoc);
        f.ir = fb.finish();
        t.m.set_function(method, std::move(f));
    }
    t.m.set_class_desc(cls, { method }, /*type_id=*/1, /*decl_id=*/1, {}, {}, false);
    const Signal h = t.var(cls), y = t.var(), after = t.var();
    const auto   x    = [&] { return t.b.member_select(t.b.handle_deref(t.get(h), cls, kLoc), 0, cls, kLoc); };
    const auto   call = [&] {
        const std::array<Operand, 1> self{ t.get(h) };
        t.b.call_virtual(method, 0, cls, self, kLoc);
    };
    const Index k_read = t.attempt([&] {
        t.set(y, t.b.load(x(), kLoc));
        t.set(after, t.num(1));
    });
    const Index k_call = t.attempt([&] {
        call();
        t.set(after, t.num(1));
    });
    t.print({ k_read, k_call, t.get(after) });
    t.set(h, t.b.class_new(cls, kLoc));
    const Index k_live = t.attempt([&] {
        t.b.store(x(), t.num(4), kLoc);
        t.set(y, t.b.load(x(), kLoc));
        call();
    });
    t.print({ k_live, t.get(y) });
    CHECK(t.run() == lines({ kind(kNull) + " " + kind(kNull) + " 0", kind(kNone) + " 4" }));
}

TEST_CASE("attempt: a check in a called function behaves as it does outside") {
    Body             t;
    const Ref        at = t.array(t.i32, 4);
    const Signal     a = t.var(at), y = t.var(), after = t.var();
    const FunctionId f = t.m.reserve_function(t.i32);
    {
        Builder  fb(t.m);
        Function fn;
        fn.name        = "f";
        fn.return_type = t.i32;
        // An out-of-range read gives the element default.
        fb.ret(
          fb.load(fb.elem_select(fb.signal(a, kLoc), fb.constant(t.m.pool.put_int(t.i32, 9), kLoc), at, kLoc), kLoc),
          kLoc);
        fn.ir = fb.finish();
        t.m.set_function(f, std::move(fn));
    }
    t.set(y, t.num(5));
    const Index k = t.attempt([&] {
        t.set(y, as_value(t.b.call(f, {}, kLoc)));
        t.set(after, t.num(1));
    });
    t.print({ k, t.get(y), t.get(after) });
    CHECK(t.run() == lines({ kind(kNone) + " 0 1" }));
}

TEST_CASE("attempt: a fault ends only the innermost body") {
    Body         t;
    const Ref    at = t.array(t.i32, 4);
    const Signal a = t.var(at), y = t.var(), inner = t.var(), after = t.var();
    const Index  bad          = t.num(9);
    const Index  outer        = t.attempt([&] {
        t.set(inner, t.attempt([&] { t.set(y, t.b.load(t.elem(a, at, bad), kLoc)); }));
        t.set(after, t.num(1));
    });
    const Index  outer_faults = t.attempt([&] {
        t.attempt([&] { t.set(y, t.num(2)); });
        t.set(y, t.b.load(t.elem(a, at, bad), kLoc));
        t.set(after, t.num(2));
    });
    t.print({ outer, t.get(inner), t.get(after), outer_faults, t.get(y) });
    CHECK(t.run() == lines({ kind(kNone) + " " + kind(kIndex) + " 1 " + kind(kIndex) + " 2" }));
}

TEST_CASE("attempt: in a loop each iteration has its own result") {
    Body             t;
    const Ref        at = t.array(t.i32, 2);
    const Signal     a = t.var(at), i = t.var(), y = t.var(), n = t.var();
    Index            more = kNoIndex;
    const ExtraSlice cond = t.region([&] { more = t.op(Inst::Tag::SLt, t.get(i), t.num(4)); });
    const ExtraSlice body = t.region([&] {
        const Index k = t.attempt([&] {
            t.set(y, t.b.load(t.elem(a, at, t.get(i)), kLoc));
            t.set(n, t.op(Inst::Tag::Add, t.get(n), t.num(1)));
        });
        t.print({ t.get(i), k });
    });
    const ExtraSlice step = t.region([&] { t.set(i, t.op(Inst::Tag::Add, t.get(i), t.num(1))); });
    t.b.loop(cond, more, body, step, false, kLoc);
    t.print({ t.get(n) });
    CHECK(t.run() == lines({ "0 " + kind(kNone), "1 " + kind(kNone), "2 " + kind(kIndex), "3 " + kind(kIndex), "2" }));
}

TEST_CASE("attempt: a nonblocking assignment after the fault does not happen") {
    Body         t;
    const Ref    at = t.array(t.i32, 4);
    const Signal a = t.var(at), y = t.var(), q = t.var(), r = t.var();
    const Index  k = t.attempt([&] {
        t.b.store_nb(t.at(q), t.num(1), kLoc);
        t.set(y, t.b.load(t.elem(a, at, t.num(9)), kLoc));
        t.b.store_nb(t.at(r), t.num(1), kLoc);
    });
    t.b.unary(Inst::Tag::Delay, t.num(1), kLoc);
    t.print({ k, t.get(q), t.get(r) });
    CHECK(t.run() == lines({ kind(kIndex) + " 1 0" }));
}

TEST_CASE("attempt: a fault in one arm leaves the whole body") {
    Body         t;
    const Ref    at = t.array(t.i32, 4);
    const Signal a = t.var(at), y = t.var(), after = t.var();
    const Index  k = t.attempt([&] {
        const Index      yes   = t.b.constant(t.m.pool.put_int(t.m.pool.bit_type, 1), kLoc);
        const ExtraSlice then  = t.region([&] { t.set(y, t.b.load(t.elem(a, at, t.num(9)), kLoc)); });
        const ExtraSlice other = t.region([] {});
        t.b.cond(yes, then, other, kLoc);
        t.set(after, t.num(1));
    });
    t.print({ k, t.get(after) });
    CHECK(t.run() == lines({ kind(kIndex) + " 0" }));
}

TEST_CASE("attempt: the other fatal errors of an expression become faults") {
    Body         t;
    const Ref    s_ty = t.m.pool.string_type;
    const Signal s = t.var(s_ty), r = t.var(s_ty), n = t.var(t.m.pool.int_type(32, true)), y = t.var();
    const std::array<std::string_view, 2> names{ "a", "b" };
    const Index                           k_tag      = t.attempt([&] {
        t.b.tagged_check(t.b.constant(t.m.pool.put_int(t.m.pool.bit_type, 0), kLoc), 1, false, "b", names, kLoc);
        t.set(y, t.num(1));
    });
    const Index                           k_negative = t.attempt(
      [&] { t.set(r, t.op(Inst::Tag::StrRepl, t.get(s), t.b.constant(t.m.pool.put_int(t.i32, ~0u), kLoc))); });
    const Index k_unknown = t.attempt([&] { t.set(r, t.op(Inst::Tag::StrRepl, t.get(s), t.get(n))); });
    // A check the frontend writes out as a report and a $fatal.
    const Index k_report = t.attempt([&] {
        t.b.severity(
          static_cast<uint32_t>(Severity::Fatal), "", "boom", {}, kLoc, 0, kNoIndex, {}, FaultKind::NullHandle);
        t.b.finish("", 1, kLoc);
    });
    t.print({ k_tag, k_negative, k_unknown, k_report, t.get(y) });
    CHECK(t.run() == lines({ kind(kTag) + " " + kind(kSize) + " " + kind(kSize) + " " + kind(kNull) + " 0" }));
}

TEST_CASE("attempt: --sanitize=bounds reports nothing for a failed check in a body") {
    Body         t;
    const Ref    at   = t.array(t.i32, 4);
    const Ref    q_ty = t.m.pool.put(Type{ .kind = Type::Kind::Queue, .element = t.i32 });
    const Signal a = t.var(at), q = t.var(q_ty), y = t.var();
    const Index  k_elem = t.attempt([&] { t.set(y, t.b.load(t.elem(a, at, t.num(9)), kLoc)); });
    const Index  k_pop  = t.attempt([&] { t.set(y, as_value(t.b.queue_pop(t.at(q), false, q_ty, kLoc))); });
    t.print({ k_elem, k_pop });
    SimulationConfig config;
    config.sanitizers = static_cast<uint32_t>(Sanitizer::Bounds);

    std::FILE* err = std::tmpfile();
    REQUIRE(err != nullptr);
    std::fflush(stderr);
    const int saved = dup(fileno(stderr));
    dup2(fileno(err), fileno(stderr));
    const std::string out = t.run(config);
    std::fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);

    CHECK(out == lines({ kind(kIndex) + " " + kind(kIndex) }));
    CHECK(std::ftell(err) == 0);
    std::fclose(err);
}

TEST_CASE("attempt: a value of the body used outside it is refused by the verifier") {
    Body         t;
    const Signal x = t.var(), y = t.var();
    Index        inner = kNoIndex;
    t.attempt([&] {
        inner = t.get(x);
        t.set(y, inner);
    });
    t.set(y, inner);
    t.m.add_process(Process{ .activation = Activation::Initial, .ir = t.b.finish() });
    const std::vector<Violation> found = verify(t.m);
    REQUIRE(found.size() == 1);
    CHECK(std::string_view(rule_name(found[0].rule)) == "attempt-escape");

    std::ostringstream os;
    print_module(t.m, os);
    CHECK(os.str().find("attempt() {") != std::string::npos);
}
