// The `attempt` instruction (ir/Opcodes.def): a body in which a failed check gives a FaultKind
// instead of an error. The frontend does not make it yet, so the bodies are built by hand and run
// through the real backend.

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "Capture.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Builder.h"
#include "ir/Jit.h"
#include "ir/Module.h"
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
        b.write(at(s), value, kLoc);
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

    // Runs the design and returns its stdout. `errors` gets its stderr, which without it must
    // be empty: a failed check in a body prints nothing.
    std::string run(const SimulationConfig& config = {}, std::string* errors = nullptr) {
        m.add_process(Process{ .activation = Activation::Initial, .ir = b.finish() });
        CHECK(verify(m).empty());
        std::FILE* err = std::tmpfile();
        REQUIRE(err != nullptr);
        std::fflush(stderr);
        const int saved = dup(fileno(stderr));
        dup2(fileno(err), fileno(stderr));
        const std::string out = clotho::test::capture_stdout([&] { run_jit(m, nullptr, config); });
        std::fflush(stderr);
        dup2(saved, fileno(stderr));
        close(saved);
        std::rewind(err);
        std::string text;
        char        buf[4096];
        for (size_t n = std::fread(buf, 1, sizeof(buf), err); n > 0; n = std::fread(buf, 1, sizeof(buf), err)) {
            text.append(buf, n);
        }
        std::fclose(err);
        if (errors != nullptr) {
            *errors = text;
        } else {
            CHECK(text == "");
        }
        return out;
    }
};

constexpr uint64_t kNone  = static_cast<uint64_t>(FaultKind::None);
constexpr uint64_t kNull  = static_cast<uint64_t>(FaultKind::NullHandle);
constexpr uint64_t kAbsent  = static_cast<uint64_t>(FaultKind::NoElement);
constexpr uint64_t kUnknown = static_cast<uint64_t>(FaultKind::UnknownIndex);
constexpr uint64_t kSelect  = static_cast<uint64_t>(FaultKind::Select);
constexpr uint64_t kTag   = static_cast<uint64_t>(FaultKind::TagMismatch);
constexpr uint64_t kSize  = static_cast<uint64_t>(FaultKind::BadSize);
constexpr uint64_t kInput = static_cast<uint64_t>(FaultKind::ConstraintInput);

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
        t.b.write(t.elem(a, at, t.get(i)), t.num(7), kLoc);
        t.set(z, t.num(1));
    });
    const Index inside   = t.attempt([&] {
        t.b.write(t.elem(a, at, t.num(3)), t.num(5), kLoc);
        t.set(y, t.b.load(t.elem(a, at, t.num(3)), kLoc));
    });
    t.print({ run_time, constant, write, inside });
    t.print({ t.get(x), t.get(y), t.get(z) });
    CHECK(t.run() == lines({ kind(kAbsent) + " " + kind(kAbsent) + " " + kind(kAbsent) + " " + kind(kNone), "1 5 0" }));
}

TEST_CASE("attempt: an unknown index is a fault of its own") {
    Body         t;
    const Ref    at = t.array(t.i32, 4);
    const Signal a = t.var(at), i = t.var(t.m.pool.int_type(32, true)), y = t.var();
    const Index  k = t.attempt([&] { t.set(y, t.b.load(t.elem(a, at, t.get(i)), kLoc)); });
    t.print({ k });
    CHECK(t.run() == lines({ kind(kUnknown) }));
}

TEST_CASE("attempt: a select out of range in whole or in part is a select fault") {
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
    CHECK(t.run() == lines({ kind(kSelect) + " " + kind(kSelect) + " " + kind(kSelect) + " " + kind(kSelect) + " " +
                             kind(kNone) }));
}

TEST_CASE("attempt: a queue element or method index that does not exist is an index fault") {
    Body         t;
    const Ref    q_ty = t.m.pool.put(Type{ .kind = Type::Kind::Queue, .element = t.i32 });
    const Signal q = t.var(q_ty), y = t.var(), ran = t.var();
    // What follows a fault must not run.
    const auto  after   = [&](uint32_t bit) { t.set(ran, t.op(Inst::Tag::Add, t.get(ran), t.num(bit))); };
    const Index k_empty = t.attempt([&] {
        t.set(y, as_value(t.b.queue_pop(t.at(q), true, q_ty, kLoc)));
        after(1);
    });
    t.b.queue_push(t.at(q), t.num(3), false, q_ty, kLoc);
    const Index k_elem   = t.attempt([&] {
        t.set(y, t.b.load(t.b.elem_select(t.at(q), t.num(1), q_ty, kLoc), kLoc));
        after(2);
    });
    const Index k_insert = t.attempt([&] {
        t.b.queue_insert(t.at(q), t.num(5), t.num(1), q_ty, kLoc);
        after(4);
    });
    const Index k_delete = t.attempt([&] {
        t.b.queue_delete(t.at(q), t.num(1), q_ty, kLoc);
        after(8);
    });
    const Index k_in     = t.attempt([&] { t.set(y, t.b.load(t.b.elem_select(t.at(q), t.num(0), q_ty, kLoc), kLoc)); });
    t.print({ k_empty, k_elem, k_insert, k_delete, k_in });
    t.print({ t.get(y), t.b.container_size(t.at(q), kLoc), t.get(ran) });
    CHECK(t.run() ==
          lines({ kind(kAbsent) + " " + kind(kAbsent) + " " + kind(kAbsent) + " " + kind(kAbsent) + " " + kind(kNone),
                  "3 1 0" }));
}

// LRM 7.4.5, 7.10.2.2, 7.8.7: the writes that may name an element that is not there.
TEST_CASE("attempt: a legal write of a missing element is no fault") {
    Body      t;
    const Ref q_ty = t.m.pool.put(Type{ .kind = Type::Kind::Queue, .element = t.i32 });
    const Ref map =
      t.m.pool.put(Type{ .kind = Type::Kind::Assoc, .element = t.i32, .fields_id = static_cast<uint32_t>(t.i32) });
    const Signal q = t.var(q_ty), a = t.var(map), y = t.var();
    t.b.queue_push(t.at(q), t.num(3), false, q_ty, kLoc);
    const Index k_past = t.attempt([&] { t.b.write(t.b.elem_select(t.at(q), t.num(5), q_ty, kLoc), t.num(4), kLoc); });
    const Index k_insert =
      t.attempt([&] { t.b.queue_insert(t.at(q), t.b.container_size(t.at(q), kLoc), t.num(7), q_ty, kLoc); });
    const Index k_key = t.attempt([&] {
        t.b.write(t.b.assoc_select(t.at(a), t.num(2), map, kLoc), t.num(9), kLoc);
        t.set(y, t.b.load(t.b.assoc_select(t.at(a), t.num(2), map, kLoc), kLoc));
    });
    t.print({ k_past, k_insert, k_key });
    t.print({ t.get(y), t.b.container_size(t.at(a), kLoc) });
    const auto element = [&](uint64_t n) { return t.b.load(t.b.elem_select(t.at(q), t.num(n), q_ty, kLoc), kLoc); };
    t.print({ t.b.container_size(t.at(q), kLoc), element(0), element(1) });
    CHECK(t.run() == lines({ kind(kAbsent) + " " + kind(kNone) + " " + kind(kNone), "9 1", "2 3 7" }));
}

// LRM 7.4.5, 7.8.6, 11.5.1: an index or a select with x or z bits, one below the range, one
// wholly outside the vector, and an out-of-range select that is written.
TEST_CASE("attempt: the kinds of invalid index") {
    Body      t;
    const Ref s32  = t.m.pool.int_type(32, false);
    const Ref l32  = t.m.pool.int_type(32, true);
    const Ref u8   = t.m.pool.int_type(8, false);
    const Ref u4   = t.m.pool.int_type(4, false);
    const Ref u1   = t.m.pool.int_type(1, false);
    const Ref at   = t.array(t.i32, 4);
    const Ref q_ty = t.m.pool.put(Type{ .kind = Type::Kind::Queue, .element = t.i32 });
    const Ref l_map =
      t.m.pool.put(Type{ .kind = Type::Kind::Assoc, .element = t.i32, .fields_id = static_cast<uint32_t>(l32) });
    const Signal a = t.var(at), q = t.var(q_ty), m = t.var(l_map), s = t.var(t.m.pool.string_type);
    const Signal v = t.var(u8), bit = t.var(u1), nib = t.var(u4), x = t.var(l32), y = t.var(), c = t.var(u8);
    // 4 bytes of value bits, then 4 of unknown bits: only bit 1 is unknown.
    const std::array<uint8_t, 8> some{ 0, 0, 0, 0, 2, 0, 0, 0 };
    const auto                   partly = [&] { return t.b.constant(t.m.pool.put_value(l32, some), kLoc); };
    const auto                   minus  = [&] { return t.b.constant(t.m.pool.put_int(s32, ~0u), kLoc); };
    t.b.queue_push(t.at(q), t.num(3), false, q_ty, kLoc);
    const auto  read = [&](Place p) { t.set(y, t.b.load(p, kLoc)); };
    const Index k[]  = {
        t.attempt([&] { read(t.elem(a, at, partly())); }),
        t.attempt([&] { read(t.b.elem_select(t.at(q), t.get(x), q_ty, kLoc)); }),
        t.attempt([&] { t.set(bit, t.b.load(t.b.bit_select(t.at(v), t.get(x), kLoc), kLoc)); }),
        t.attempt([&] { read(t.b.assoc_select(t.at(m), t.get(x), l_map, kLoc)); }),
        t.attempt([&] { read(t.elem(a, at, minus())); }),
        t.attempt([&] { read(t.b.elem_select(t.at(q), minus(), q_ty, kLoc)); }),
        t.attempt([&] { t.set(c, t.op(Inst::Tag::StrGetc, t.get(s), minus())); }),
        t.attempt([&] { t.set(nib, t.b.load(t.b.part_select(t.at(v), 15, 12, kLoc), kLoc)); }),
        t.attempt([&] { t.set(nib, t.b.load(t.b.dyn_part_select(t.at(v), t.num(8), 4, kLoc), kLoc)); }),
        t.attempt(
          [&] { t.b.write(t.b.part_select(t.at(v), 9, 6, kLoc), t.b.constant(t.m.pool.put_int(u4, 15), kLoc), kLoc); }),
    };
    for (const Index one : k) {
        t.print({ one });
    }
    // LRM 7.10.2.2, 7.10.2.3, 7.8.6: nothing is inserted, deleted or allocated.
    const Index methods[] = {
        t.attempt([&] { t.b.queue_insert(t.at(q), t.get(x), t.num(9), q_ty, kLoc); }),
        t.attempt([&] { t.b.queue_insert(t.at(q), partly(), t.num(9), q_ty, kLoc); }),
        t.attempt([&] { t.b.queue_insert(t.at(q), minus(), t.num(9), q_ty, kLoc); }),
        t.attempt([&] { t.b.queue_delete(t.at(q), t.get(x), q_ty, kLoc); }),
        t.attempt([&] { t.b.queue_delete(t.at(q), partly(), q_ty, kLoc); }),
        t.attempt([&] { t.b.queue_delete(t.at(q), minus(), q_ty, kLoc); }),
        t.attempt([&] { t.b.write(t.b.assoc_select(t.at(m), t.get(x), l_map, kLoc), t.num(1), kLoc); }),
    };
    for (const Index one : methods) {
        t.print({ one });
    }
    t.print({ t.b.container_size(t.at(q), kLoc),
              t.b.load(t.b.elem_select(t.at(q), t.num(0), q_ty, kLoc), kLoc),
              t.b.container_size(t.at(m), kLoc) });
    t.print({ t.get(v) });
    // A read of a string past its end is 0 (Table 6-9) and no fault; `partly` and `x` have
    // unknown bits, `minus` none.
    std::string expected;
    for (const uint64_t of : { kUnknown,
                               kUnknown,
                               kSelect,
                               kUnknown,
                               kAbsent,
                               kAbsent,
                               kNone,
                               kSelect,
                               kSelect,
                               kSelect,
                               // The methods.
                               kUnknown,
                               kUnknown,
                               kAbsent,
                               kUnknown,
                               kUnknown,
                               kAbsent,
                               kUnknown }) {
        expected += kind(of) + "\n";
    }
    CHECK(t.run() == expected + "1 3 0\n0\n");
}

TEST_CASE("attempt: a dynamic array element that does not exist is an index fault") {
    Body         t;
    const Ref    d_ty = t.m.pool.put(Type{ .kind = Type::Kind::DynArray, .element = t.i32 });
    const Signal d = t.var(d_ty), x = t.var(t.m.pool.int_type(32, true)), y = t.var();
    const auto   at = [&](Index i) { return t.b.elem_select(t.at(d), i, d_ty, kLoc); };
    t.b.dyn_array_new(t.at(d), t.num(2), std::nullopt, d_ty, kLoc);
    t.set(y, t.num(5));
    const Index k[] = {
        t.attempt([&] { t.set(y, t.b.load(at(t.num(2)), kLoc)); }),
        t.attempt([&] { t.set(y, t.b.load(at(t.get(x)), kLoc)); }),
        t.attempt([&] { t.b.write(at(t.num(2)), t.num(9), kLoc); }),
        t.attempt([&] { t.b.write(at(t.get(x)), t.num(9), kLoc); }),
    };
    t.print({ k[0], k[1], k[2], k[3] });
    t.print(
      { t.get(y), t.b.container_size(t.at(d), kLoc), t.b.load(at(t.num(0)), kLoc), t.b.load(at(t.num(1)), kLoc) });
    CHECK(t.run() ==
          lines({ kind(kAbsent) + " " + kind(kUnknown) + " " + kind(kAbsent) + " " + kind(kUnknown), "5 2 0 0" }));
}

// LRM 11.3.5: the errors of an operand that is not evaluated do not occur.
TEST_CASE("attempt: a check in an arm that is not taken is not made") {
    Body           t;
    const uint32_t fields = t.m.pool.intern_struct_fields({ { "x", t.i32, 0 } });
    const Ref      cls    = t.m.pool.put(Type{ .kind = Type::Kind::Class, .fields_id = fields });
    t.m.add_class_desc({ .class_ref = cls, .slots = {}, .type_id = 1, .name = "c", .decl_id = 1, .ifaces = {} });
    const Signal h = t.var(cls), y = t.var(), after = t.var();
    const auto   yes = [&](bool v) { return t.b.constant(t.m.pool.put_int(t.m.pool.bit_type, v), kLoc); };
    const auto   x   = [&] {
        return t.b.load(t.b.member_select(t.b.handle_deref(t.get(h), cls, kLoc), 0, cls, kLoc), kLoc);
    };
    const Index k_cond = t.attempt([&] {
        const ExtraSlice then  = t.region([&] { t.set(y, x()); });
        const ExtraSlice other = t.region([] {});
        t.b.cond(yes(false), then, other, kLoc);
        t.set(after, t.num(1));
    });
    const auto  lazy   = [&](bool take) {
        return t.attempt([&] {
            Index            a = kNoIndex, b = kNoIndex;
            const ExtraSlice then  = t.region([&] { a = x(); });
            const ExtraSlice other = t.region([&] { b = t.num(5); });
            t.set(y, t.b.select_lazy(yes(take), then, a, other, b, kLoc));
        });
    };
    const Index k_other = lazy(false);
    const Index k_taken = lazy(true);
    t.print({ k_cond, k_other, k_taken, t.get(y), t.get(after) });
    CHECK(t.run() == lines({ kind(kNone) + " " + kind(kNone) + " " + kind(kNull) + " 5 1" }));
}

TEST_CASE("attempt: a null virtual interface is a null fault") {
    Body         t;
    const Signal member = t.var(), y = t.var();
    const Ref    i64 = t.m.pool.int_type(64, false);
    const Index  k   = t.attempt([&] {
        const Index null = t.b.constant(t.m.pool.put_int(i64, 0), kLoc);
        t.set(y, t.b.load(t.b.iface_signal(null, member, kNoVifSlot, kLoc), kLoc));
    });
    t.print({ k });
    CHECK(t.run() == lines({ kind(kNull) }));
}

TEST_CASE("attempt: an absent associative array entry is a fault unless the user gave a default") {
    Body      t;
    const Ref map =
      t.m.pool.put(Type{ .kind = Type::Kind::Assoc, .element = t.i32, .fields_id = static_cast<uint32_t>(t.i32) });
    const Signal a = t.var(map), d = t.var(map), y = t.var();
    t.b.write(t.b.assoc_select(t.at(a), t.num(1), map, kLoc), t.num(10), kLoc);
    t.b.write(t.b.assoc_default(t.at(d), map, kLoc), t.num(20), kLoc);
    const Index k_absent = t.attempt([&] { t.set(y, t.b.load(t.b.assoc_select(t.at(a), t.num(2), map, kLoc), kLoc)); });
    const Index k_present =
      t.attempt([&] { t.set(y, t.b.load(t.b.assoc_select(t.at(a), t.num(1), map, kLoc), kLoc)); });
    t.print({ k_absent, k_present, t.get(y) });
    const Index k_default =
      t.attempt([&] { t.set(y, t.b.load(t.b.assoc_select(t.at(d), t.num(2), map, kLoc), kLoc)); });
    t.print({ k_default, t.get(y), t.b.container_size(t.at(a), kLoc) });
    CHECK(t.run() == lines({ kind(kAbsent) + " " + kind(kNone) + " 10", kind(kNone) + " 20 1" }));
}

TEST_CASE("attempt: a string is read past its end as 0, and a write there is a fault") {
    Body              t;
    const std::string text = "ab";
    const Ref         ab =
      t.m.pool.put_value(t.m.pool.string_type, std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
    const Ref    byte = t.m.pool.int_type(8, false);
    const Signal s = t.var(t.m.pool.string_type), c = t.var(byte), ran = t.var();
    t.set(s, t.b.constant(ab, kLoc));
    const Index k_get = t.attempt([&] {
        t.set(c, t.op(Inst::Tag::StrGetc, t.get(s), t.num(2)));
        t.set(ran, t.num(1));
    });
    const Index k_put = t.attempt([&] {
        t.b.str_putc(t.at(s), t.num(5), t.b.constant(t.m.pool.put_int(byte, 'x'), kLoc), kLoc);
        t.set(ran, t.num(1));
    });
    const Index k_in = t.attempt([&] { t.set(c, t.op(Inst::Tag::StrGetc, t.get(s), t.num(1))); });
    t.print({ k_get, k_put, k_in, t.get(c), t.get(ran) });
    const std::array<FmtArg, 1> text_arg{ FmtArg{ t.get(s) } };
    t.b.display("%s", true, text_arg, kLoc);
    CHECK(t.run() == lines({ kind(kNone) + " " + kind(kAbsent) + " " + kind(kNone) + " 98 1", "ab" }));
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
    t.m.add_class_desc(
      { .class_ref = cls, .slots = { method }, .type_id = 1, .name = "c", .decl_id = 1, .ifaces = {} });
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
        t.b.write(x(), t.num(4), kLoc);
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

TEST_CASE("attempt: the runtime's checks in a called function are not the body's") {
    Body             t;
    const Ref        q_ty = t.m.pool.put(Type{ .kind = Type::Kind::Queue, .element = t.i32 });
    const Ref        byte = t.m.pool.int_type(8, false);
    const Signal     q = t.var(q_ty), s = t.var(t.m.pool.string_type), a = t.var(), b = t.var(byte), after = t.var();
    const FunctionId f = t.m.reserve_function(t.m.pool.void_type);
    {
        Builder  fb(t.m);
        Function fn;
        fn.name        = "f";
        fn.return_type = t.m.pool.void_type;
        // LRM 7.10.2.4, 6.16.3: both give 0.
        fb.write(fb.signal(a, kLoc), as_value(fb.queue_pop(fb.signal(q, kLoc), true, q_ty, kLoc)), kLoc);
        fb.write(
          fb.signal(b, kLoc),
          fb.binary(
            Inst::Tag::StrGetc, fb.load(fb.signal(s, kLoc), kLoc), fb.constant(t.m.pool.put_int(t.i32, 3), kLoc), kLoc),
          kLoc);
        fb.ret_void(kLoc);
        fn.ir = fb.finish();
        t.m.set_function(f, std::move(fn));
    }
    t.set(a, t.num(5));
    const Index k = t.attempt([&] {
        t.b.call(f, {}, kLoc);
        t.set(after, t.num(1));
    });
    t.print({ k, t.get(a), t.get(b), t.get(after) });
    CHECK(t.run() == lines({ kind(kNone) + " 0 0 1" }));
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
    CHECK(t.run() == lines({ kind(kNone) + " " + kind(kAbsent) + " 1 " + kind(kAbsent) + " 2" }));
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
    CHECK(t.run() ==
          lines({ "0 " + kind(kNone), "1 " + kind(kNone), "2 " + kind(kAbsent), "3 " + kind(kAbsent), "2" }));
}

TEST_CASE("attempt: a nonblocking assignment after the fault does not happen") {
    Body         t;
    const Ref    at = t.array(t.i32, 4);
    const Signal a = t.var(at), y = t.var(), q = t.var(), r = t.var();
    const Index  k = t.attempt([&] {
        t.b.write(t.at(q), t.num(1), kLoc, WriteWhen::Nba);
        t.set(y, t.b.load(t.elem(a, at, t.num(9)), kLoc));
        t.b.write(t.at(r), t.num(1), kLoc, WriteWhen::Nba);
    });
    t.b.unary(Inst::Tag::Delay, t.num(1), kLoc);
    t.print({ k, t.get(q), t.get(r) });
    CHECK(t.run() == lines({ kind(kAbsent) + " 1 0" }));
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
    CHECK(t.run() == lines({ kind(kAbsent) + " 0" }));
}

TEST_CASE("attempt: the other fatal errors of an expression become faults") {
    Body         t;
    const Ref    s_ty = t.m.pool.string_type;
    const Signal s = t.var(s_ty), r = t.var(s_ty), n = t.var(t.m.pool.int_type(32, true)), ran = t.var();
    const std::array<std::string_view, 2> names{ "a", "b" };
    const auto  after      = [&](uint32_t bit) { t.set(ran, t.op(Inst::Tag::Add, t.get(ran), t.num(bit))); };
    const Index k_tag      = t.attempt([&] {
        t.b.tagged_check(t.b.constant(t.m.pool.put_int(t.m.pool.bit_type, 0), kLoc), 1, false, "b", names, kLoc);
        after(1);
    });
    const Index k_negative = t.attempt([&] {
        t.set(r, t.op(Inst::Tag::StrRepl, t.get(s), t.b.constant(t.m.pool.put_int(t.i32, ~0u), kLoc)));
        after(2);
    });
    const Index k_unknown  = t.attempt([&] {
        t.set(r, t.op(Inst::Tag::StrRepl, t.get(s), t.get(n)));
        after(4);
    });
    // A check the frontend writes out as a report and a $fatal.
    const Index k_report = t.attempt([&] {
        t.b.severity(
          static_cast<uint32_t>(Severity::Fatal), "", "boom", {}, kLoc, 0, kNoIndex, {}, FaultKind::NullHandle);
        t.b.finish("", 1, kLoc);
        after(8);
    });
    t.print({ k_tag, k_negative, k_unknown, k_report, t.get(ran) });
    CHECK(t.run() == lines({ kind(kTag) + " " + kind(kSize) + " " + kind(kSize) + " " + kind(kNull) + " 0" }));
}

// A report that a constraint input makes ends the body with its fault, and is not printed from it.
TEST_CASE("attempt: a report of a constraint input ends the body and prints nothing") {
    Body         t;
    const Signal ran = t.var();
    const Index  k   = t.attempt([&] {
        t.b.severity(static_cast<uint32_t>(Severity::Fatal),
                     "",
                     "constraint input",
                     {},
                     kLoc,
                     0,
                     kNoIndex,
                     {},
                     FaultKind::ConstraintInput);
        t.b.finish("", 1, kLoc);
        t.set(ran, t.num(1));
    });
    t.print({ k, t.get(ran) });
    CHECK(t.run() == lines({ kind(kInput) + " 0" }));
}

// LRM 11.9, 11.4.12.2 and the string operators of 6.16.
TEST_CASE("attempt: the checks that pass leave the body running") {
    Body              t;
    const std::string text = "ab";
    const Ref         ab =
      t.m.pool.put_value(t.m.pool.string_type, std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
    const Ref                             s_ty = t.m.pool.string_type;
    const Signal                          s = t.var(s_ty), twice = t.var(s_ty), none = t.var(s_ty), ran = t.var();
    const std::array<std::string_view, 2> names{ "a", "b" };
    t.set(s, t.b.constant(ab, kLoc));
    t.set(none, t.get(s));
    const Index k = t.attempt([&] {
        t.b.tagged_check(t.b.constant(t.m.pool.put_int(t.m.pool.bit_type, 1), kLoc), 1, false, "b", names, kLoc);
        t.set(twice, t.op(Inst::Tag::StrRepl, t.get(s), t.num(2)));
        t.set(none, t.op(Inst::Tag::StrRepl, t.get(s), t.num(0)));
        const ExtraSlice then = t.region([&] {
            t.b.severity(
              static_cast<uint32_t>(Severity::Fatal), "", "boom", {}, kLoc, 0, kNoIndex, {}, FaultKind::NullHandle);
            t.b.finish("", 1, kLoc);
        });
        t.b.cond(t.b.constant(t.m.pool.put_int(t.m.pool.bit_type, 0), kLoc), then, t.region([] {}), kLoc);
        t.set(ran, t.num(1));
    });
    t.print({ k, t.get(ran) });
    const std::array<FmtArg, 2> texts{ FmtArg{ t.get(twice) }, FmtArg{ t.get(none) } };
    t.b.display("[%s][%s]", true, texts, kLoc);
    CHECK(t.run() == lines({ kind(kNone) + " 1", "[abab][]" }));
}

TEST_CASE("attempt: --sanitize=bounds reports nothing for a failed check in a body") {
    Body         t;
    const Ref    at   = t.array(t.i32, 4);
    const Ref    q_ty = t.m.pool.put(Type{ .kind = Type::Kind::Queue, .element = t.i32 });
    const Ref    map  = t.m.pool.put(Type{
      .kind = Type::Kind::Assoc, .element = t.i32, .fields_id = static_cast<uint32_t>(t.m.pool.int_type(32, true)) });
    const Signal a = t.var(at), q = t.var(q_ty), m = t.var(map), y = t.var(), s = t.var(t.m.pool.string_type);
    const Signal v = t.var(t.m.pool.int_type(8, false)), bit = t.var(t.m.pool.int_type(1, false));
    const Signal x = t.var(t.m.pool.int_type(32, true)), c = t.var(t.m.pool.int_type(8, false));
    const Index  k[] = {
        t.attempt([&] { t.set(y, t.b.load(t.elem(a, at, t.num(9)), kLoc)); }),
        t.attempt([&] { t.set(y, as_value(t.b.queue_pop(t.at(q), false, q_ty, kLoc))); }),
        t.attempt([&] { t.b.queue_insert(t.at(q), t.num(5), t.num(1), q_ty, kLoc); }),
        t.attempt([&] { t.b.queue_delete(t.at(q), t.num(0), q_ty, kLoc); }),
        t.attempt([&] { t.set(y, t.b.load(t.b.assoc_select(t.at(m), t.get(x), map, kLoc), kLoc)); }),
        t.attempt([&] { t.set(c, t.op(Inst::Tag::StrGetc, t.get(s), t.num(1))); }),
        t.attempt([&] { t.set(bit, t.b.load(t.b.bit_select(t.at(v), t.num(9), kLoc), kLoc)); }),
    };
    for (const Index one : k) {
        t.print({ one });
    }
    // Outside a body the same read is reported.
    t.set(y, t.b.load(t.elem(a, at, t.num(9)), kLoc));
    SimulationConfig config;
    config.sanitizers = static_cast<uint32_t>(Sanitizer::Bounds);
    std::string       errors;
    const std::string out = t.run(config, &errors);
    std::string       expected;
    for (const uint64_t of : { kAbsent, kAbsent, kAbsent, kAbsent, kUnknown, kNone, kSelect }) {
        expected += kind(of) + "\n";
    }
    CHECK(out == expected);
    size_t warnings = 0;
    for (size_t p = errors.find("warning:"); p != std::string::npos; p = errors.find("warning:", p + 1)) {
        ++warnings;
    }
    CHECK_MESSAGE(warnings == 1, errors);
}

TEST_CASE("attempt: a report that leaves the body may stand where a value is used after it") {
    // What the frontend writes for a member of a virtual interface that no instance can bind:
    // a report with a fault kind, a $finish, and a load that stands for the member.
    Body         t;
    const Signal tmp = t.var(), y = t.var(), n = t.var();
    const auto   member = [&] {
        t.b.severity(
          static_cast<uint32_t>(Severity::Fatal), "", "null", {}, kLoc, 0, kNoIndex, {}, FaultKind::NullHandle);
        t.b.finish("", 1, kLoc);
        return t.get(tmp);
    };
    Index k = kNoIndex;
    SUBCASE("an arm of a select") {
        const Index yes = t.b.constant(t.m.pool.put_int(t.m.pool.bit_type, 1), kLoc);
        k               = t.attempt([&] {
            Index            a = kNoIndex, b = kNoIndex;
            const ExtraSlice then  = t.region([&] { a = member(); });
            const ExtraSlice other = t.region([&] { b = t.num(5); });
            t.set(y, t.b.select_lazy(yes, then, a, other, b, kLoc));
        });
    }
    SUBCASE("a loop condition") {
        k = t.attempt([&] {
            Index            more = kNoIndex;
            const ExtraSlice cond = t.region([&] { more = t.op(Inst::Tag::UGt, member(), t.num(0)); });
            const ExtraSlice body = t.region([&] { t.set(y, t.num(1)); });
            t.b.loop(cond, more, body, t.region([] {}), false, kLoc);
        });
    }
    SUBCASE("a loop step") {
        k = t.attempt([&] {
            Index            more = kNoIndex;
            const ExtraSlice cond = t.region([&] { more = t.op(Inst::Tag::ULt, t.get(n), t.num(3)); });
            const ExtraSlice body = t.region([&] { t.set(n, t.op(Inst::Tag::Add, t.get(n), t.num(1))); });
            const ExtraSlice step = t.region([&] { t.set(y, member()); });
            t.b.loop(cond, more, body, step, false, kLoc);
        });
    }
    t.print({ k, t.get(y) });
    CHECK(t.run() == lines({ kind(kNull) + " 0" }));
}

// The counts of the loops around and inside a body, which a fault leaves and a `continue` jumps
// within (docs/design/feedback.md).
TEST_CASE("attempt: --feedback counts the passes and exits that happen") {
    Body             t;
    const Ref        at = t.array(t.i32, 2);
    const Signal     a = t.var(at), i = t.var(), j = t.var(), y = t.var(), n = t.var();
    const auto       add  = [&](Signal s) { t.set(s, t.op(Inst::Tag::Add, t.get(s), t.num(1))); };
    Index            more = kNoIndex;
    const ExtraSlice cond = t.region([&] { more = t.op(Inst::Tag::SLt, t.get(i), t.num(4)); });
    const ExtraSlice body = t.region([&] {
        const Index k = t.attempt([&] {
            t.set(j, t.num(0));
            Index            in    = kNoIndex;
            const ExtraSlice test  = t.region([&] { in = t.op(Inst::Tag::SLt, t.get(j), t.num(3)); });
            const ExtraSlice inner = t.region([&] {
                const Index      odd  = t.op(Inst::Tag::Eq, t.get(j), t.num(1));
                const ExtraSlice skip = t.region([&] { t.b.continue_(kLoc); });
                t.b.cond(odd, skip, t.region([] {}), kLoc);
                t.set(y, t.b.load(t.elem(a, at, t.get(i)), kLoc));
                add(n);
            });
            t.b.loop(test, in, inner, t.region([&] { add(j); }), false, kLoc);
        });
        t.print({ k });
    });
    t.b.loop(cond, more, body, t.region([&] { add(i); }), false, kLoc);
    t.print({ t.get(n) });

    const std::string report =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".feedback")).string();
    SimulationConfig config;
    config.feedback_report = report;
    CHECK(t.run(config) == lines({ kind(kNone), kind(kNone), kind(kAbsent), kind(kAbsent), "4" }));
    const std::string counts = clotho::test::detail::read_file(report);
    std::filesystem::remove(report);
    // The inner loop runs 3 passes twice and leaves in its first pass twice.
    CHECK_MESSAGE(counts.find("continue 8 exit 2") != std::string::npos, counts);
    CHECK_MESSAGE(counts.find("continue 4 exit 1") != std::string::npos, counts);
}

// A check in a function a body calls ends the run, as it does anywhere else.
TEST_CASE("attempt: a null handle in a called function still ends the run") {
    const clotho::test::DesignRun run =
      clotho::test::detail::spawn_design("", /*capture_err=*/true, /*env=*/{}, clotho::test::attempt_callee_flag);
    CHECK(clotho::test::design_exit_code(run) == 1);
    CHECK(run.out.empty());
    CHECK(run.err.find("dereference of a null class handle") != std::string::npos);
}

namespace clotho::test {

int run_attempt_callee() {
    Body           t;
    const uint32_t fields = t.m.pool.intern_struct_fields({ { "x", t.i32, 0 } });
    const Ref      cls    = t.m.pool.put(Type{ .kind = Type::Kind::Class, .fields_id = fields });
    t.m.add_class_desc({ .class_ref = cls, .slots = {}, .type_id = 1, .name = "c", .decl_id = 1, .ifaces = {} });
    const Signal     h = t.var(cls), y = t.var();
    const FunctionId f = t.m.reserve_function(t.m.pool.void_type);
    {
        Builder  fb(t.m);
        Function fn;
        fn.name            = "f";
        fn.return_type     = t.m.pool.void_type;
        const Index handle = fb.load(fb.signal(h, kLoc), kLoc);
        fb.write(
          fb.signal(y, kLoc), fb.load(fb.member_select(fb.handle_deref(handle, cls, kLoc), 0, cls, kLoc), kLoc), kLoc);
        fb.ret_void(kLoc);
        fn.ir = fb.finish();
        t.m.set_function(f, std::move(fn));
    }
    const Index k = t.attempt([&] { t.b.call(f, {}, kLoc); });
    t.print({ k });
    t.m.add_process(Process{ .activation = Activation::Initial, .ir = t.b.finish() });
    return run_jit(t.m);
}

} // namespace clotho::test
