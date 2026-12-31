#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Capture.h"
#include "Subprocess.h"
#include "runtime/Runtime.h"
#include "runtime/svdpi.h"

namespace {

// Shared state threaded through rt_wheel_tick as the opaque context, so the
// non-capturing C callback can reach test bookkeeping and the wheel itself.
struct Context {
    rt_wheel*        wheel = nullptr;
    std::vector<int> order;
};

// An awaiter-like object embedding an intrusive rt_timer, mirroring how a design
// would own its timer node.
struct Awaiter {
    rt_timer timer{};
    int      id       = 0;
    uint64_t fired_at = 0;
};

// Recover the owning Awaiter from its embedded timer node.
Awaiter& owner(rt_timer* t) {
    return *reinterpret_cast<Awaiter*>(reinterpret_cast<char*>(t) - offsetof(Awaiter, timer));
}

// Log the fire order and the tick each timer fired at.
void record(rt_timer* t, void* ctx) {
    auto&    c = *static_cast<Context*>(ctx);
    Awaiter& a = owner(t);
    a.fired_at = rt_wheel_now(c.wheel);
    c.order.push_back(a.id);
}

} // namespace

TEST_CASE("the runtime wheel jumps over empty ticks and fires its timers in order") {
    rt_wheel w;
    rt_wheel_init(&w);
    Context c{ .wheel = &w };
    Awaiter a{ .id = 1 };
    Awaiter b{ .id = 2 };

    rt_wheel_schedule(&w, &a.timer, 5, &record);
    rt_wheel_schedule(&w, &b.timer, 2, &record);
    CHECK(rt_wheel_now(&w) == 0);

    rt_wheel_tick(&w, &c); // tick 1 is empty -> jump straight to 2
    CHECK(rt_wheel_now(&w) == 2);
    REQUIRE(c.order.size() == 1);
    CHECK(c.order[0] == 2);

    rt_wheel_tick(&w, &c); // jump to 5
    CHECK(rt_wheel_now(&w) == 5);
    REQUIRE(c.order.size() == 2);
    CHECK(c.order[1] == 1);
    CHECK(a.fired_at == 5);
    CHECK(b.fired_at == 2);

    rt_wheel_deinit(&w);
}

TEST_CASE("a runtime-wheel callback may re-arm its own timer across a deadline beyond one revolution") {
    rt_wheel w;
    rt_wheel_init(&w);
    Context c{ .wheel = &w };
    Awaiter a{ .id = 7 };

    // A deadline several revolutions out exercises the overflow heap and cascade.
    rt_wheel_schedule(&w, &a.timer, 4 * 256 + 3, &record);
    rt_wheel_tick(&w, &c);

    CHECK(rt_wheel_now(&w) == 4 * 256 + 3);
    REQUIRE(c.order.size() == 1);
    CHECK(c.order[0] == 7);
    CHECK(a.fired_at == 4 * 256 + 3);

    rt_wheel_deinit(&w);
}

TEST_CASE("rt_wheel_tick on an idle runtime wheel is a no-op") {
    rt_wheel w;
    rt_wheel_init(&w);
    Context c{ .wheel = &w };

    rt_wheel_tick(&w, &c);
    CHECK(rt_wheel_now(&w) == 0);
    CHECK(c.order.empty());

    rt_wheel_deinit(&w);
}

TEST_CASE("rt_readmem with a null z_base loads values without touching z memory") {
    // Two adjacent 8-bit elements, mm word (2 bytes) each, no z word: stride 2.
    // A z write through a null-z layout would clobber the next element's mm word.
    const std::string path_s =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".hex")).string();
    const char* path = path_s.c_str();
    std::FILE*  f    = std::fopen(path, "wb");
    REQUIRE(f != nullptr);
    std::fputs("a5 3c\n", f);
    std::fclose(f);

    // The filename crosses the ABI as a right-justified packed-ASCII vector
    // (byte 0 = last character).
    std::vector<char> packed;
    for (size_t k = std::strlen(path); k-- > 0;) {
        packed.push_back(path[k]);
    }

    uint8_t mm[4] = { 0xee, 0xee, 0xee, 0xee };
    rt_readmem(packed.data(),
               static_cast<uint32_t>(packed.size()),
               mm,
               nullptr,
               2,
               8,
               nullptr,
               0,
               0,
               1,
               0,
               2,
               0,
               0,
               0,
               0,
               /*flags: hex, 2-state*/ 1,
               nullptr,
               nullptr);

    // must = may = value for a 2-state load: mm word is val | (val << 8).
    CHECK(mm[0] == 0xa5);
    CHECK(mm[1] == 0xa5);
    CHECK(mm[2] == 0x3c);
    CHECK(mm[3] == 0x3c);
    std::remove(path);
}

TEST_CASE("rt_readmem loads the words that exist and drops the others") {
    // A memory [0:3] of which only the words at positions 1 and 2 have storage, as a
    // slice that hangs off its array leaves (LRM 7.4.5): the pointer is at position 1,
    // and the file's words 0 and 3 fall outside. Two-byte slots, no z word.
    const std::string path_s =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".hex")).string();
    const char* path = path_s.c_str();
    std::FILE*  f    = std::fopen(path, "wb");
    REQUIRE(f != nullptr);
    std::fputs("a1 a2 a3 a4\n", f);
    std::fclose(f);
    std::vector<char> packed;
    for (size_t k = std::strlen(path); k-- > 0;) {
        packed.push_back(path[k]);
    }
    const auto size = static_cast<uint32_t>(packed.size());

    uint8_t mm[8] = { 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee };
    rt_readmem(packed.data(),
               size,
               mm + 2,
               nullptr,
               2,
               8,
               nullptr,
               0,
               0,
               3,
               /*lo_word=*/1,
               /*word_count=*/2,
               0,
               0,
               0,
               0,
               1,
               nullptr,
               nullptr);
    CHECK(mm[0] == 0xee);
    CHECK(mm[1] == 0xee);
    CHECK(mm[2] == 0xa2);
    CHECK(mm[3] == 0xa2);
    CHECK(mm[4] == 0xa3);
    CHECK(mm[5] == 0xa3);
    CHECK(mm[6] == 0xee);
    CHECK(mm[7] == 0xee);

    // A load that names no word changes nothing and reports nothing changed.
    CHECK(rt_readmem(packed.data(), size, mm, nullptr, 2, 8, nullptr, 0, 0, 3, 0, 0, 0, 0, 0, 0, 1, nullptr, nullptr) ==
          0);
    CHECK(mm[0] == 0xee);
    CHECK(mm[2] == 0xa2);
    std::remove(path);
}

TEST_CASE("rt_readmem walks the words of a queue's ring from its head slot") {
    // A queue of three two-byte words in a ring of four slots, whose head is the last:
    // word 0 is on slot 3, word 1 wraps to slot 0 and word 2 is on slot 1; slot 2 is not
    // one of its words.
    const std::string path_s =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".hex")).string();
    const char* path = path_s.c_str();
    std::FILE*  f    = std::fopen(path, "wb");
    REQUIRE(f != nullptr);
    std::fputs("a1 a2 a3 a4\n", f);
    std::fclose(f);
    std::vector<char> packed;
    for (size_t k = std::strlen(path); k-- > 0;) {
        packed.push_back(path[k]);
    }
    const auto size = static_cast<uint32_t>(packed.size());

    uint8_t ring[8] = { 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee };
    CHECK(rt_readmem(packed.data(),
                     size,
                     ring,
                     nullptr,
                     2,
                     8,
                     nullptr,
                     0,
                     0,
                     2,
                     0,
                     3,
                     /*ring_head=*/3,
                     /*ring_cap=*/4,
                     0,
                     0,
                     1,
                     nullptr,
                     nullptr) == 3);
    CHECK(ring[0] == 0xa2);
    CHECK(ring[1] == 0xa2);
    CHECK(ring[2] == 0xa3);
    CHECK(ring[3] == 0xa3);
    CHECK(ring[4] == 0xee);
    CHECK(ring[5] == 0xee);
    CHECK(ring[6] == 0xa1);
    CHECK(ring[7] == 0xa1);

    // The words that exist may be a window of the array: positions 1 and 2 of [0:3], the
    // first of them on slot 0.
    uint8_t window[8] = { 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee, 0xee };
    rt_readmem(packed.data(),
               size,
               window,
               nullptr,
               2,
               8,
               nullptr,
               0,
               0,
               3,
               /*lo_word=*/1,
               /*word_count=*/2,
               /*ring_head=*/0,
               /*ring_cap=*/4,
               0,
               0,
               1,
               nullptr,
               nullptr);
    CHECK(window[0] == 0xa2);
    CHECK(window[1] == 0xa2);
    CHECK(window[2] == 0xa3);
    CHECK(window[3] == 0xa3);
    CHECK(window[4] == 0xee);
    CHECK(window[6] == 0xee);
    std::remove(path);
}

namespace {

struct LoggedUpdate {
    rt_nba_rec header;
    uint64_t   value;
};

std::vector<uint64_t> performed;
bool                  commits_append = false;

LoggedUpdate* log_update(const rt_nba_kind& kind, uint64_t value) {
    if (static_cast<size_t>(rt_nba_log.end - rt_nba_log.at) >= kind.size) {
        rt_nba_log.at += kind.size;
    } else {
        rt_nba_grow(kind.size);
    }
    auto* const u = reinterpret_cast<LoggedUpdate*>(rt_nba_log.at - kind.size);
    *u            = { .header = { .kind = &kind, .owner = nullptr }, .value = value };
    return u;
}

void* commit_one(void* rec, void*) {
    const auto* u = static_cast<LoggedUpdate*>(rec);
    performed.push_back(u->value);
    if (commits_append) {
        log_update(*u->header.kind, u->value + 1'000'000);
    }
    return static_cast<uint8_t*>(rec) + u->header.kind->size;
}

} // namespace

namespace {

std::vector<int*> woken;

void wake_one(void* owner) {
    woken.push_back(static_cast<int*>(owner));
}

// Asks, between other owners, for a wake of one of 1000 owners.
void* commit_and_wake(void* rec, void*) {
    static std::array<int, 1000> owners;
    const auto*                  u = static_cast<LoggedUpdate*>(rec);
    CHECK(woken.empty()); // no wake before all updates are performed
    rt_nba_wake_later(wake_one, &owners[u->value % owners.size()]);
    return static_cast<uint8_t*>(rec) + u->header.kind->size;
}

} // namespace

TEST_CASE("a wake asked for during a pass runs once, after its updates") {
    const rt_nba_kind kind{ .commit = commit_and_wake, .size = sizeof(LoggedUpdate) };
    rt_nba_reset();
    for (int pass = 0; pass < 2; ++pass) {
        CAPTURE(pass);
        for (uint64_t k = 0; k < 3'000; ++k) {
            log_update(kind, k);
        }
        rt_nba_commit(rt_nba_log.at);
        CHECK(woken.size() == 1000);
        std::ranges::sort(woken);
        CHECK(std::ranges::adjacent_find(woken) == woken.end());
        woken.clear();
    }
    rt_nba_reset();
}

TEST_CASE("the log performs updates in order, and those a commit adds with the next pass") {
    // Two sizes, one larger than a chunk, so that records cross chunks at every kind of boundary.
    const rt_nba_kind small{ .commit = commit_one, .size = sizeof(LoggedUpdate) };
    const rt_nba_kind large{ .commit = commit_one, .size = 200'000 };
    rt_nba_reset();
    for (int pass = 0; pass < 3; ++pass) {
        CAPTURE(pass);
        performed.clear();
        std::vector<uint64_t>      want;
        std::vector<LoggedUpdate*> at;
        for (uint64_t k = 1; k <= 20'000; ++k) {
            // Two in a row, one last and, in the second pass, one first, behind a chunk left empty.
            const bool is_large = k == 7'000 || k == 7'001 || k == 20'000 || (pass == 1 && k == 1);
            at.push_back(log_update(is_large ? large : small, k));
            want.push_back(k);
        }
        bool kept = true;
        for (size_t k = 0; k < at.size(); ++k) {
            kept = kept && at[k]->value == want[k]; // none moved
        }
        CHECK(kept);

        commits_append = true;
        rt_nba_commit(rt_nba_log.at);
        commits_append = false;
        CHECK(performed == want);
        CHECK(rt_nba_log.at != rt_nba_log.start);

        for (uint64_t& value : want) {
            value += 1'000'000;
        }
        performed.clear();
        rt_nba_commit(rt_nba_log.at);
        CHECK(performed == want);
        CHECK(rt_nba_log.at == rt_nba_log.start);
    }
    rt_nba_reset();
}

namespace {

// The bytes of an rt_string as a std::string, via the public getc API.
std::string str_bytes(const rt_string& s) {
    std::string out;
    const auto  n = rt_string_len(&s);
    for (uint64_t k = 0; k < n; ++k) {
        out += static_cast<char>(rt_string_getc(&s, static_cast<int32_t>(k)));
    }
    return out;
}

// The allocation site every string call below reports against. A test drives the
// runtime directly, with no JIT'd design to bake a real source location into a
// constant global, so this stands in for one: it is only ever read on the fatal
// path, which no test here reaches.
constexpr rt_loc        kLoc{ .where = "<runtime test>", .line = "", .line_no = 0, .column = 0, .end_column = 0 };
constexpr rt_alloc_site kSite{ .loc = &kLoc, .what = "string", .name = nullptr };

// A guard pairing init with deinit so tests can't leak on CHECK failures.
struct Str {
    rt_string s;
    Str() {
        rt_string_init(&s);
    }
    explicit Str(std::string_view v) {
        rt_string_init(&s);
        rt_string_assign_bytes(&s, v.data(), v.size(), &kSite);
    }
    ~Str() {
        rt_string_deinit(&s);
    }
    Str(const Str&)            = delete;
    Str& operator=(const Str&) = delete;
};

} // namespace

TEST_CASE("rt_string_data is NUL-terminated at byte[len] (C-string interop)") {
    // Empty, short inline, exactly the inline cap (30), one past (heap), and a long
    // heap string — rt_string_data must be a valid C string in every form.
    for (const size_t n : { size_t{ 0 }, size_t{ 1 }, size_t{ 15 }, size_t{ 30 }, size_t{ 31 }, size_t{ 200 } }) {
        std::string v;
        for (size_t k = 0; k < n; ++k) {
            v += static_cast<char>('a' + k % 26);
        }
        Str         s(v);
        const char* c = rt_string_data(&s.s);
        REQUIRE(rt_string_len(&s.s) == n);
        CHECK(c[n] == '\0');            // terminator at byte[len]
        CHECK(std::string(c) == v);     // C-string view equals the content
    }
}

TEST_CASE("rt_string keeps the length authoritative with an embedded NUL") {
    Str s(std::string_view("ab\0cd", 5)); // 5 bytes including a mid-string NUL
    CHECK(rt_string_len(&s.s) == 5);                 // full length preserved
    CHECK(rt_string_data(&s.s)[5] == '\0');          // terminator still at byte[len]
    CHECK(std::strlen(rt_string_data(&s.s)) == 2);   // C view stops at the embedded NUL
}

TEST_CASE("32 zero bytes are a constructed empty rt_string") {
    // Generated code builds an empty string by zeroing its storage, and zeroed
    // design state holds strings nobody initialized, so the all-zero image has
    // to behave as rt_string_init's does under every operation.
    rt_string zeroed;
    std::memset(&zeroed, 0, sizeof(zeroed));
    CHECK(rt_string_len(&zeroed) == 0);
    CHECK(rt_string_data(&zeroed)[0] == '\0');

    Str inited;
    CHECK(std::memcmp(&zeroed, &inited.s, sizeof(zeroed)) == 0);
    CHECK(rt_string_cmp(&zeroed, &inited.s) == 0);

    // Writable through both forms, and empty again once released.
    for (const size_t n : { size_t{ 1 }, size_t{ 30 }, size_t{ 31 }, size_t{ 100 } }) {
        const std::string v(n, 'x');
        rt_string_assign_bytes(&zeroed, v.data(), v.size(), &kSite);
        CHECK(str_bytes(zeroed) == v);
        rt_string_deinit(&zeroed);
        CHECK(rt_string_len(&zeroed) == 0);
        CHECK(rt_string_data(&zeroed)[0] == '\0');
    }
}

TEST_CASE("rt_string round-trips byte sequences across the inline/heap boundary") {
    Str s;
    CHECK(rt_string_len(&s.s) == 0);

    // Lengths straddling the 30-byte inline capacity, both growing and shrinking.
    for (const size_t n : { size_t{ 0 }, size_t{ 1 }, size_t{ 30 }, size_t{ 31 }, size_t{ 32 }, size_t{ 100 },
                            size_t{ 1000 }, size_t{ 31 }, size_t{ 0 }, size_t{ 500 } }) {
        std::string v;
        for (size_t k = 0; k < n; ++k) {
            v += static_cast<char>('a' + k % 26);
        }
        rt_string_assign_bytes(&s.s, v.data(), v.size(), &kSite);
        CHECK(rt_string_len(&s.s) == n);
        CHECK(str_bytes(s.s) == v);
    }
}

TEST_CASE("rt_string_assign deep-copies and tolerates self-assignment") {
    Str a{ "hello world, this string is long enough to live on the heap" };
    Str b;
    rt_string_assign(&b.s, &a.s, &kSite);
    CHECK(str_bytes(b.s) == str_bytes(a.s));

    // Deep copy: mutating the source must not affect the copy.
    rt_string_putc(&a.s, 0, 'H');
    CHECK(str_bytes(b.s)[0] == 'h');

    rt_string_assign(&a.s, &a.s, &kSite);
    CHECK(str_bytes(a.s)[0] == 'H');
}

TEST_CASE("rt_string_getc and putc enforce the LRM out-of-range and NUL rules") {
    Str s{ "abc" };
    CHECK(rt_string_getc(&s.s, 0) == 'a');
    CHECK(rt_string_getc(&s.s, 2) == 'c');
    CHECK(rt_string_getc(&s.s, 3) == 0);
    CHECK(rt_string_getc(&s.s, -1) == 0);

    rt_string_putc(&s.s, 1, 'X');
    CHECK(str_bytes(s.s) == "aXc");
    rt_string_putc(&s.s, 3, 'q');  // OOB: ignored
    rt_string_putc(&s.s, -1, 'q'); // OOB: ignored
    rt_string_putc(&s.s, 0, 0);    // NUL: ignored
    CHECK(str_bytes(s.s) == "aXc");
}

TEST_CASE("rt_string_cmp and icmp order in strcmp fashion") {
    Str abc{ "abc" };
    Str abd{ "abd" };
    Str ab{ "ab" };
    Str upper{ "ABC" };
    Str empty;

    CHECK(rt_string_cmp(&abc.s, &abd.s) < 0);
    CHECK(rt_string_cmp(&abd.s, &abc.s) > 0);
    CHECK(rt_string_cmp(&ab.s, &abc.s) < 0); // prefix orders before its extension
    CHECK(rt_string_cmp(&abc.s, &abc.s) == 0);
    CHECK(rt_string_cmp(&empty.s, &abc.s) < 0);
    CHECK(rt_string_cmp(&upper.s, &abc.s) < 0); // 'A' < 'a' in byte order

    CHECK(rt_string_icmp(&upper.s, &abc.s) == 0);
    CHECK(rt_string_icmp(&upper.s, &abd.s) < 0);
}

TEST_CASE("rt_string_substr yields the inclusive range or empty on invalid bounds") {
    Str s{ "hello" };
    Str d;
    rt_string_substr(&d.s, &s.s, 1, 3, &kSite);
    CHECK(str_bytes(d.s) == "ell");
    rt_string_substr(&d.s, &s.s, 0, 4, &kSite);
    CHECK(str_bytes(d.s) == "hello");
    rt_string_substr(&d.s, &s.s, -1, 2, &kSite); // i < 0
    CHECK(rt_string_len(&d.s) == 0);
    rt_string_substr(&d.s, &s.s, 3, 2, &kSite); // j < i
    CHECK(rt_string_len(&d.s) == 0);
    rt_string_substr(&d.s, &s.s, 0, 5, &kSite); // j >= len
    CHECK(rt_string_len(&d.s) == 0);
}

TEST_CASE("rt_string_concat handles aliasing and empty parts; repl handles count zero") {
    Str a{ "foo" };
    Str b{ "bar" };
    Str empty;

    const rt_string* parts1[] = { &a.s, &empty.s, &b.s };
    Str              d;
    rt_string_concat(&d.s, parts1, 3, &kSite);
    CHECK(str_bytes(d.s) == "foobar");

    // dst aliases a part: a = {a, b}.
    const rt_string* parts2[] = { &a.s, &b.s };
    rt_string_concat(&a.s, parts2, 2, &kSite);
    CHECK(str_bytes(a.s) == "foobar");

    Str r;
    rt_string_repl(&r.s, &b.s, 3, &kSite);
    CHECK(str_bytes(r.s) == "barbarbar");
    rt_string_repl(&r.s, &b.s, 0, &kSite);
    CHECK(rt_string_len(&r.s) == 0);
}

TEST_CASE("rt_string_toupper and tolower transform ASCII letters, aliasing allowed") {
    Str s{ "Hello, World 123!" };
    Str d;
    rt_string_toupper(&d.s, &s.s, &kSite);
    CHECK(str_bytes(d.s) == "HELLO, WORLD 123!");
    rt_string_tolower(&d.s, &d.s, &kSite);
    CHECK(str_bytes(d.s) == "hello, world 123!");
}

TEST_CASE("rt_string_from_packed drops zero bytes and masks the partial top byte") {
    // LRM §6.16 example: string'(12'ha41) — bytes MSB-first are 0x0a, 0x41.
    Str           d;
    const uint8_t v12[2] = { 0x41, 0x0a }; // little-endian val plane
    rt_string_from_packed(&d.s, v12, 12, &kSite);
    CHECK(str_bytes(d.s) == "\x0a\x41");

    // A zero byte inside the value is dropped.
    const uint8_t v24[4] = { 0x42, 0x00, 0x41, 0x00 }; // 24'h410042, plane_bytes(24)=4
    rt_string_from_packed(&d.s, v24, 24, &kSite);
    CHECK(str_bytes(d.s) == "AB");

    const uint8_t zero[1] = { 0x00 };
    rt_string_from_packed(&d.s, zero, 8, &kSite);
    CHECK(rt_string_len(&d.s) == 0);

    // Top-byte masking: bits above width read as 0. 12-bit value whose buffer
    // byte 1 carries junk above bit 3.
    const uint8_t vjunk[2] = { 0x41, 0xf0 };
    rt_string_from_packed(&d.s, vjunk, 12, &kSite);
    CHECK(str_bytes(d.s) == "A");
}

TEST_CASE("rt_string_to_packed right-justifies with left truncation and zero fill") {
    Str     s{ "AB" }; // 0x41 0x42
    uint8_t out8[8] = {};

    rt_string_to_packed(&s.s, out8, 16);
    CHECK(out8[0] == 0x42);
    CHECK(out8[1] == 0x41);

    // Wider than the string: zero-filled on the left.
    rt_string_to_packed(&s.s, out8, 32);
    CHECK(out8[0] == 0x42);
    CHECK(out8[1] == 0x41);
    CHECK(out8[2] == 0x00);
    CHECK(out8[3] == 0x00);

    // Narrower: truncated on the left, keeping the low bytes.
    rt_string_to_packed(&s.s, out8, 8);
    CHECK(out8[0] == 0x42);

    // Partial top byte masks to the width.
    Str t{ "\x0a\x41" };
    rt_string_to_packed(&t.s, out8, 12);
    CHECK(out8[0] == 0x41);
    CHECK(out8[1] == 0x0a);

    Str empty;
    rt_string_to_packed(&empty.s, out8, 16);
    CHECK(out8[0] == 0x00);
    CHECK(out8[1] == 0x00);
}

// The value of the atoi family in `base`: the must plane. Its unknown planes are checked by the
// tests that have unknown digits.
int32_t atoi_value(const Str& s, int32_t base) {
    uint32_t must = 0;
    uint32_t may  = 0;
    uint32_t z    = 0;
    rt_string_atoi_base(&s.s, base, &must, &may, &z);
    return static_cast<int32_t>(must);
}

TEST_CASE("rt_string_atoi family scans leading digits, no sign or whitespace") {
    Str s{ "123" };
    CHECK(atoi_value(s, 10) == 123);

    Str neg{ "-123" };
    CHECK(atoi_value(neg, 10) == 0); // no sign handling (LRM 6.16.9)

    Str ws{ "  123" };
    CHECK(atoi_value(ws, 10) == 0); // no leading-whitespace skip

    Str us{ "1_2_3" };
    CHECK(atoi_value(us, 10) == 123); // '_' separators skipped

    Str partial{ "12abc" };
    CHECK(atoi_value(partial, 10) == 12); // stops at the first non-digit

    Str none{ "abc" };
    CHECK(atoi_value(none, 10) == 0);

    Str empty;
    CHECK(atoi_value(empty, 10) == 0);

    Str overflow{ "4294967296123" }; // wraps mod 2^32
    CHECK(atoi_value(overflow, 10) == 123);

    Str hex{ "ff" };
    CHECK(atoi_value(hex, 16) == 255);
    Str oct{ "17" };
    CHECK(atoi_value(oct, 8) == 15);
    Str bin{ "101" };
    CHECK(atoi_value(bin, 2) == 5);
}

TEST_CASE("rt_string_atoi family reads x and z digits in bases 2, 8 and 16 as unknown bits") {
    // LRM 5.7.1: an x digit is 4 unknown bits in base 16, 3 in base 8 and 1 in base 2; a z or ?
    // digit is the same, with the z plane set. Base 10 has no unknown digit (LRM 6.16.9).
    uint32_t must = 0;
    uint32_t may  = 0;
    uint32_t z    = 0;

    Str hex_x{ "1x" };
    rt_string_atoi_base(&hex_x.s, 16, &must, &may, &z);
    CHECK(must == 0x10);
    CHECK(may == 0x1f);
    CHECK(z == 0);

    Str hex_z{ "1z" };
    rt_string_atoi_base(&hex_z.s, 16, &must, &may, &z);
    CHECK(must == 0x10);
    CHECK(may == 0x1f);
    CHECK(z == 0x0f);

    Str hex_q{ "1?" };
    rt_string_atoi_base(&hex_q.s, 16, &must, &may, &z);
    CHECK(z == 0x0f);

    Str oct_x{ "7x" };
    rt_string_atoi_base(&oct_x.s, 8, &must, &may, &z);
    CHECK(must == 0x38);
    CHECK(may == 0x3f);
    CHECK(z == 0);

    Str bin_z{ "1z" };
    rt_string_atoi_base(&bin_z.s, 2, &must, &may, &z);
    CHECK(must == 0x2);
    CHECK(may == 0x3);
    CHECK(z == 0x1);

    // Base 10 stops at x.
    Str dec_x{ "12x" };
    rt_string_atoi_base(&dec_x.s, 10, &must, &may, &z);
    CHECK(must == 12);
    CHECK(may == 12);
    CHECK(z == 0);

    // A leading x also fills the bits to its left, as in a literal (LRM 5.7.1).
    Str lead{ "x1" };
    rt_string_atoi_base(&lead.s, 16, &must, &may, &z);
    CHECK(must == 0x01);
    CHECK(may == 0xfffffff1);
    CHECK(z == 0);
}

TEST_CASE("rt_string_atoreal accepts leading whitespace and '+', unlike atoi") {
    Str s{ "3.14" };
    CHECK(rt_string_atoreal(&s.s) == doctest::Approx(3.14));

    Str ws{ "  -3.14" };
    CHECK(rt_string_atoreal(&ws.s) == doctest::Approx(-3.14));

    Str plus{ "+3.14" };
    CHECK(rt_string_atoreal(&plus.s) == doctest::Approx(3.14));

    Str exp{ "3.14e2" };
    CHECK(rt_string_atoreal(&exp.s) == doctest::Approx(314.0));

    Str none{ "abc" };
    CHECK(rt_string_atoreal(&none.s) == 0.0);
}

// LRM 21.3.4.3 a): a vertical tab is no white space, so the leading white space of atoreal does not skip it.
TEST_CASE("rt_string_atoreal does not skip a vertical tab") {
    Str vt{ "\v3.14" };
    CHECK(rt_string_atoreal(&vt.s) == 0.0);
}

TEST_CASE("rt_string itoa family formats sign + magnitude, not two's-complement") {
    Str d;
    rt_string_itoa(&d.s, 123, &kSite);
    CHECK(str_bytes(d.s) == "123");
    rt_string_itoa(&d.s, -123, &kSite);
    CHECK(str_bytes(d.s) == "-123");

    rt_string_hextoa(&d.s, 255, &kSite);
    CHECK(str_bytes(d.s) == "ff");
    rt_string_hextoa(&d.s, -256, &kSite); // sign + magnitude, matching iverilog
    CHECK(str_bytes(d.s) == "-100");

    rt_string_octtoa(&d.s, 8, &kSite);
    CHECK(str_bytes(d.s) == "10");
    rt_string_bintoa(&d.s, 5, &kSite);
    CHECK(str_bytes(d.s) == "101");
}

TEST_CASE("rt_string_realtoa formats at full round-trip precision") {
    Str d;
    rt_string_realtoa(&d.s, 3.14, &kSite);
    CHECK(str_bytes(d.s) == "3.14");
    rt_string_realtoa(&d.s, 100.0, &kSite);
    CHECK(str_bytes(d.s) == "100"); // no trailing ".0"
    rt_string_realtoa(&d.s, 123456789.123, &kSite);
    CHECK(str_bytes(d.s) == "123456789.123"); // full precision, unlike iverilog's %g
}

// -- rt_fwrite real formatting --

namespace {

// A value-form descriptor for the tests: single-word planes given by value.
// capture_fwrite materializes the pointer-based rt_arg with stable backing
// storage (all test operands are <= 64 bits, so one word per plane).
struct Arg {
    uint32_t width;
    uint32_t flags;
    uint64_t val;
    uint64_t xz;
    uint64_t z;
};

// Capture what rt_fwrite writes to the standard-output MCD.
std::string capture_fwrite(const char* fmt, std::initializer_list<Arg> args) {
    return clotho::test::capture_stdout([&] {
        // `store` holds each plane triple; a deque keeps element addresses stable as
        // it grows, so the rt_arg plane pointers stay valid through rt_fwrite.
        std::deque<std::array<uint64_t, 3>> store;
        std::vector<rt_arg>                 argv;
        for (const Arg& a : args) {
            if ((a.flags & 2u) != 0) {
                argv.push_back(rt_arg{ a.width, a.flags, reinterpret_cast<const uint64_t*>(a.val), nullptr, nullptr });
                continue;
            }
            store.push_back({ a.val, a.xz, a.z });
            const auto& w = store.back();
            argv.push_back(rt_arg{ a.width, a.flags, &w[0], &w[1], &w[2] });
        }
        rt_fwrite(1, fmt, static_cast<uint32_t>(std::strlen(fmt)), static_cast<uint32_t>(argv.size()), argv.data());
    });
}

// A real-flagged descriptor (val = double bit pattern, flags bit 2 + signed).
Arg real_arg(double v) {
    uint64_t pat = 0;
    std::memcpy(&pat, &v, sizeof pat);
    return Arg{ 64, 0b101u, pat, 0, 0 };
}

} // namespace

TEST_CASE("rt_fwrite renders reals with %e / %f / %g and C passthrough") {
    CHECK(capture_fwrite("%f", { real_arg(3.6) }) == "3.600000");
    CHECK(capture_fwrite("%e", { real_arg(1234.5) }) == "1.234500e+03");
    CHECK(capture_fwrite("%g", { real_arg(3.6) }) == "3.6");
    CHECK(capture_fwrite("%g", { real_arg(0.00001234) }) == "1.234e-05");

    // Full C flag / width / precision passthrough (LRM 21.2 Table 21-2).
    CHECK(capture_fwrite("%10.3g|", { real_arg(3.14159) }) == "      3.14|");
    CHECK(capture_fwrite("%-8.2f|", { real_arg(2.5) }) == "2.50    |");
    CHECK(capture_fwrite("%08.2f", { real_arg(-1.5) }) == "-0001.50");

    // Case variants and non-finite values follow C.
    CHECK(capture_fwrite("%E", { real_arg(1234.5) }) == "1.234500E+03");
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(capture_fwrite("%f", { real_arg(inf) }) == "inf");
    CHECK(capture_fwrite("%g", { real_arg(-inf) }) == "-inf");
    CHECK(capture_fwrite("%f", { real_arg(std::numeric_limits<double>::quiet_NaN()) }) == "nan");
}

TEST_CASE("rt_fwrite integer specifiers are unchanged around real fields") {
    // Mixed integer + real fields consume descriptors in order; integer
    // fields keep the width-honoring justification (LRM §21.2.1.2).
    CHECK(capture_fwrite("a=%0d r=%g", { Arg{ 32, 1, 42, 0, 0 }, real_arg(0.5) }) == "a=42 r=0.5");
    CHECK(capture_fwrite("%5d", { Arg{ 8, 0, 7, 0, 0 } }) == "    7");
}

// -- svdpi.h packed-vector accessors (LRM Annex H) --

TEST_CASE("svdpi bit-select round-trips across word boundaries") {
    svBitVecVal b[2] = { 0, 0 }; // 64 bits
    for (int i = 0; i < 64; ++i) {
        svPutBitselBit(b, i, static_cast<svBit>(i % 5 == 0 ? 1 : 0));
    }
    for (int i = 0; i < 64; ++i) {
        CHECK(svGetBitselBit(b, i) == static_cast<svBit>(i % 5 == 0 ? 1 : 0));
    }
    CHECK(b[0] == 0x42108421u); // bits 0,5,10,15,20,25,30 set in the low word
}

TEST_CASE("svdpi logic bit-select encodes 0/1/Z/X into aval/bval") {
    svLogicVecVal v = { 0, 0 };
    svPutBitselLogic(&v, 0, sv_0);
    svPutBitselLogic(&v, 1, sv_1);
    svPutBitselLogic(&v, 2, sv_z);
    svPutBitselLogic(&v, 3, sv_x);
    CHECK(svGetBitselLogic(&v, 0) == sv_0);
    CHECK(svGetBitselLogic(&v, 1) == sv_1);
    CHECK(svGetBitselLogic(&v, 2) == sv_z);
    CHECK(svGetBitselLogic(&v, 3) == sv_x);
    // aval = value-or-X bits (1 and X): bits 1,3. bval = unknown bits (Z and X): 2,3.
    CHECK(v.aval == 0xAu);
    CHECK(v.bval == 0xCu);
}

TEST_CASE("svdpi part-select extracts and inserts a slice") {
    const svBitVecVal s = 0x1234ABCDu;
    svBitVecVal       d = 0;
    svGetPartselBit(&d, &s, 8, 8); // s[15:8]
    CHECK(d == 0xABu);

    svBitVecVal e = 0;
    svPutPartselBit(&e, 0xABu, 8, 8); // write 0xAB at bit 8
    CHECK(e == 0x0000AB00u);
}

TEST_CASE("svdpi logic part-select preserves x/z") {
    svLogicVecVal s = { 0, 0 };
    svPutBitselLogic(&s, 4, sv_x);
    svPutBitselLogic(&s, 5, sv_z);
    svPutBitselLogic(&s, 6, sv_1);
    svLogicVecVal d = { 0, 0 };
    svGetPartselLogic(&d, &s, 4, 3); // s[6:4] -> d[2:0]
    CHECK(svGetBitselLogic(&d, 0) == sv_x);
    CHECK(svGetBitselLogic(&d, 1) == sv_z);
    CHECK(svGetBitselLogic(&d, 2) == sv_1);
}

// -- svScope (LRM 35.5.3): one scope per top + user data --

TEST_CASE("svdpi scope: get/set, name, and per-key user data") {
    rt_svdpi_scope_register("top.dut", 7, 0);
    svScope s = svGetScope();
    REQUIRE(s != nullptr);
    CHECK(std::string(svGetNameFromScope(s)) == "top.dut");
    CHECK(svGetScopeFromName("top.dut") == s);
    CHECK(svGetScopeFromName("nope") == nullptr);

    // svSetScope swaps the active scope and returns the previous.
    CHECK(svSetScope(s) == s);

    // User data is per (scope, key); absent keys read null.
    int a = 11, b = 22;
    CHECK(svGetUserData(s, const_cast<char*>("a")) == nullptr);
    svPutUserData(s, const_cast<char*>("a"), &a);
    svPutUserData(s, const_cast<char*>("b"), &b);
    CHECK(svGetUserData(s, const_cast<char*>("a")) == &a);
    CHECK(svGetUserData(s, const_cast<char*>("b")) == &b);

    // Re-registering at index 0 rebuilds the table, so the user data is cleared (a
    // fresh simulation in the same process starts clean).
    rt_svdpi_scope_register("m", 1, 0);
    CHECK(svGetUserData(svGetScope(), const_cast<char*>("a")) == nullptr);
    CHECK(std::string(svGetNameFromScope(svGetScope())) == "m");
}

// A multi-top design registers one scope per top: each resolves by name to its own
// handle carrying its own user data, the first top is the default active scope, and
// registering at index 0 again rebuilds the whole table.
TEST_CASE("svdpi scope: multiple tops each get their own scope handle") {
    rt_svdpi_scope_register("ta", 2, 0);
    rt_svdpi_scope_register("tb", 2, 1);

    const svScope a = svGetScopeFromName("ta");
    const svScope b = svGetScopeFromName("tb");
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    CHECK(a != b);
    CHECK(std::string(svGetNameFromScope(a)) == "ta");
    CHECK(std::string(svGetNameFromScope(b)) == "tb");
    CHECK(svGetScopeFromName("tc") == nullptr);

    // The first top registered is the default active scope; svSetScope swaps it.
    CHECK(svGetScope() == a);
    CHECK(svSetScope(b) == a);
    CHECK(svGetScope() == b);

    // User data is per scope, so the same key holds a different value in each.
    int x = 1, y = 2;
    svPutUserData(a, const_cast<char*>("k"), &x);
    svPutUserData(b, const_cast<char*>("k"), &y);
    CHECK(svGetUserData(a, const_cast<char*>("k")) == &x);
    CHECK(svGetUserData(b, const_cast<char*>("k")) == &y);

    // Index 0 clears the table: the second top is gone, the user data is reset, and
    // the newly registered first top is active again.
    rt_svdpi_scope_register("ta", 2, 0);
    CHECK(svGetScopeFromName("tb") == nullptr);
    const svScope fresh = svGetScopeFromName("ta");
    REQUIRE(fresh != nullptr);
    CHECK(svGetScope() == fresh);
    CHECK(svGetUserData(fresh, const_cast<char*>("k")) == nullptr);
}

// A call of a context import makes its declaration scope current and puts the caller's
// back: nested calls unwind in order, the index follows the current scope, and a null
// svSetScope leaves none current.
TEST_CASE("svdpi scope: enter and leave bracket a call, and the index follows the current scope") {
    rt_svdpi_scope_register("top", 3, 0);
    rt_svdpi_scope_register("top.u0", 6, 1);
    rt_svdpi_scope_register("top.u0.blk[1]", 13, 2);
    CHECK(rt_svdpi_scope_index() == 0);
    CHECK(std::string(rt_svdpi_scope_name()) == "top");

    void* const outer = rt_svdpi_scope_enter(1);
    CHECK(rt_svdpi_scope_index() == 1);
    CHECK(svGetScope() == svGetScopeFromName("top.u0"));
    void* const inner = rt_svdpi_scope_enter(2);
    CHECK(std::string(svGetNameFromScope(svGetScope())) == "top.u0.blk[1]");
    // C changes the scope and does not put it back: the call's end does.
    svSetScope(svGetScopeFromName("top"));
    rt_svdpi_scope_leave(inner);
    CHECK(rt_svdpi_scope_index() == 1);
    rt_svdpi_scope_leave(outer);
    CHECK(rt_svdpi_scope_index() == 0);

    svSetScope(nullptr);
    CHECK(rt_svdpi_scope_index() == UINT32_MAX);
    CHECK(rt_svdpi_scope_name() == nullptr);
    rt_svdpi_scope_register("top", 3, 0);
}

// -- svdpi open-array descriptor + element marshal (LRM 35.5.6.2) --

TEST_CASE("svdpi open array: 1-D descriptor accessors") {
    int data[4] = { 10, 20, 30, 40 };
    rt_svopen a{ data, 0, 3, 4, sizeof(int), 32, 0 }; // int a[0:3], zero-copy
    auto*     h = static_cast<svOpenArrayHandle>(&a);
    CHECK(svDimensions(h) == 1);
    CHECK(svSize(h, 1) == 4);
    CHECK(svLeft(h, 1) == 0);
    CHECK(svRight(h, 1) == 3);
    CHECK(svLow(h, 1) == 0);
    CHECK(svHigh(h, 1) == 3);
    CHECK(svIncrement(h, 1) == -1); // left < right
    CHECK(svGetArrayPtr(h) == data);
    CHECK(*static_cast<int*>(svGetArrElemPtr1(h, 0)) == 10);
    CHECK(*static_cast<int*>(svGetArrElemPtr1(h, 3)) == 40);
}

TEST_CASE("svdpi open array: descending bounds normalize the element index") {
    int       data[3] = { 300, 200, 100 };            // C order: a[0], a[1], a[2] (H.7.3)
    rt_svopen a{ data, 2, 0, 3, sizeof(int), 32, 0 }; // int a[2:0]
    auto*     h = static_cast<svOpenArrayHandle>(&a);
    CHECK(svIncrement(h, 1) == 1); // left >= right
    CHECK(*static_cast<int*>(svGetArrElemPtr1(h, 2)) == 100); // a[2] -> C index 2
    CHECK(*static_cast<int*>(svGetArrElemPtr1(h, 0)) == 300); // a[0] -> C index 0
}

// The element pack/unpack marshal (any width, 2-state / 4-state, x/z, z-elided
// slots) is emitted inline as LLVM IR at the DPI call site, so it is exercised
// end-to-end against verilator in dpi_test.cpp rather than unit-tested here.

// -- What the link gives the runtime ------------------------------------------
//
// The C library's memory and string functions are the ones this binary runs and the
// ones it hands to generated code (ir/Jit.cpp exposes &std::memset and the rest). An
// archive that defines the same names takes them over for the whole program, with no
// link error: a definition in a linked object beats one in a shared library even when
// it is weak. libsva's bundled compiler-rt did exactly that, and every `new` zeroed
// its object with a byte loop.
//
// Checked where the C library is a shared object, which is where a second definition
// wins quietly. An address-sanitized build is left out: the sanitizer's interceptors
// carry these names on purpose.
#if defined(__SANITIZE_ADDRESS__)
#define CLOTHO_TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define CLOTHO_TEST_ASAN 1
#endif
#endif

#if defined(__linux__) && defined(__GLIBC__) && !defined(CLOTHO_TEST_ASAN)
#include <dlfcn.h>

namespace {

void in_this_binary() {}

// The base of the object `address` is in, or null.
const void* object_of(const void* address) {
    Dl_info info{};
    return dladdr(address, &info) != 0 ? info.dli_fbase : nullptr;
}

} // namespace

TEST_CASE("link: the C library's memory and string functions are not replaced") {
    const void* const here = object_of(reinterpret_cast<const void*>(&in_this_binary));
    REQUIRE(here != nullptr);
    // Through volatile pointers, so each address is the one a call would reach rather
    // than something the compiler knows about the name.
    void* (*volatile set)(void*, int, std::size_t)                 = &std::memset;
    void* (*volatile copy)(void*, const void*, std::size_t)        = &std::memcpy;
    void* (*volatile move)(void*, const void*, std::size_t)        = &std::memmove;
    int (*volatile compare)(const void*, const void*, std::size_t) = &std::memcmp;
    std::size_t (*volatile length)(const char*)                    = &std::strlen;
    const void* const found[] = {
        object_of(reinterpret_cast<const void*>(set)),  object_of(reinterpret_cast<const void*>(copy)),
        object_of(reinterpret_cast<const void*>(move)), object_of(reinterpret_cast<const void*>(compare)),
        object_of(reinterpret_cast<const void*>(length)),
    };
    for (const void* const object : found) {
        CHECK(object != nullptr);
        CHECK(object != here);
    }
}
#endif
