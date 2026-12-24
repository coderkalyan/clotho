#include <doctest/doctest.h>

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "Subprocess.h"
#include "ir/Jit.h"
#include "runtime/Runtime.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors queue_test.cpp / dynamic_array_test.cpp).
// Associative-array behaviour below follows LRM 7.8/7.9. iverilog 13 cannot parse
// an associative-array declaration at all, and verilator violates LRM 7.8 by
// CREATING an entry on a read of an absent key (its num()/foreach then include
// the phantom key).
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

// The same under `config`, with what the run wrote to stderr in `err`: the diagnostics a sanitizer
// reports.
std::string run_capture_err(std::string_view source, const ir::SimulationConfig& config, std::string& err) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* out_tmp = std::tmpfile();
    std::FILE* err_tmp = std::tmpfile();
    REQUIRE(out_tmp != nullptr);
    REQUIRE(err_tmp != nullptr);

    std::fflush(stdout);
    std::fflush(stderr);
    const int saved_out = dup(fileno(stdout));
    const int saved_err = dup(fileno(stderr));
    dup2(fileno(out_tmp), fileno(stdout));
    dup2(fileno(err_tmp), fileno(stderr));

    ir::run_jit(*r.module, nullptr, config);

    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved_out, fileno(stdout));
    dup2(saved_err, fileno(stderr));
    close(saved_out);
    close(saved_err);

    const auto slurp = [](std::FILE* f) {
        std::rewind(f);
        std::string s;
        char        buf[256];
        size_t      n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
            s.append(buf, n);
        }
        std::fclose(f);
        return s;
    };
    err = slurp(err_tmp);
    return slurp(out_tmp);
}

// Count non-overlapping occurrences of `needle` in `hay`.
size_t count_substr(const std::string& hay, std::string_view needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + needle.size())) {
        ++n;
    }
    return n;
}

} // namespace

// a[k] write creates the entry; read returns the value; num() counts entries;
// a read of an absent key returns the element default and does NOT create it
// (LRM 7.8 — verilator wrongly creates it, so num stays 2 here for clotho).
TEST_CASE("assoc integral put/get/num, absent-read no create") {
    constexpr std::string_view src = R"(
        module m;
            int a[int];
            initial begin
                a[5] = 100;
                a[2] = 200;
                $display("num=%0d a5=%0d a2=%0d", a.num(), a[5], a[2]);
                $display("miss=%0d numafter=%0d", a[7], a.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=2 a5=100 a2=200\nmiss=0 numafter=2\n");
}

// exists() reports membership without creating; delete(k) removes one entry;
// delete() clears all (LRM 7.9.1/7.9.2).
// LRM 7.8.7: the write allocates the entry, here in the array the value is read from.
TEST_CASE("assoc a new entry assigned from another entry of the same array") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } pair_t;
            string s[int];
            pair_t p[int];
            int    wrong = 0;
            initial begin
                s[0] = "a value long enough to live on the heap";
                p[0] = '{11, 22};
                for (int i = 1; i < 100; i++) begin s[i] = s[i-1]; p[i] = p[i-1]; end
                foreach (s[i]) if (s[i] != "a value long enough to live on the heap") wrong++;
                foreach (p[i]) if (p[i] != pair_t'{11, 22}) wrong++;
                $display("%0d %0d %0d", s.num(), p.num(), wrong);
            end
        endmodule
    )") == "100 100 0\n");
}

TEST_CASE("assoc exists/delete/delete-all") {
    constexpr std::string_view src = R"(
        module m;
            int a[int];
            initial begin
                a[5] = 1; a[2] = 2; a[9] = 3;
                $display("ex5=%0d ex7=%0d", a.exists(5), a.exists(7));
                a.delete(2);
                $display("num=%0d ex2=%0d", a.num(), a.exists(2));
                a.delete();
                $display("cleared=%0d", a.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "ex5=1 ex7=0\nnum=2 ex2=0\ncleared=0\n");
}

// foreach binds the loop variable to each key in ASCENDING key order
// (LRM 7.9.3), regardless of insertion order.
TEST_CASE("assoc foreach ascending key order") {
    constexpr std::string_view src = R"(
        module m;
            int a[int];
            int k;
            initial begin
                a[9] = 90; a[2] = 20; a[5] = 50; a[7] = 70;
                foreach (a[k]) $display("k=%0d v=%0d", k, a[k]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "k=2 v=20\nk=5 v=50\nk=7 v=70\nk=9 v=90\n");
}

// A signed key type orders negative keys below positive ones (the normalized
// offset-binary form makes two's-complement sort numerically).
TEST_CASE("assoc signed key ordering") {
    constexpr std::string_view src = R"(
        module m;
            int a[int];
            int k;
            initial begin
                a[3] = 1; a[-7] = 2; a[0] = 3; a[-1] = 4;
                foreach (a[k]) $display("k=%0d", k);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "k=-7\nk=-1\nk=0\nk=3\n");
}

// first/last seed the min/max key; next/prev step; each returns 1 while a key
// remains, 0 at the end (LRM 7.9.3/7.9.4). next/prev accept an absent probe key.
TEST_CASE("assoc first/last/next/prev traversal") {
    constexpr std::string_view src = R"(
        module m;
            int a[int];
            int k;
            initial begin
                a[10] = 0; a[20] = 0; a[30] = 0;
                void'(a.first(k)); $display("first=%0d", k);
                void'(a.last(k));  $display("last=%0d", k);
                k = 20; void'(a.next(k)); $display("next20=%0d", k);
                k = 20; void'(a.prev(k)); $display("prev20=%0d", k);
                k = 15; void'(a.next(k)); $display("next15=%0d", k);
                k = 30; $display("nextend=%0d", a.next(k));
                k = 10; $display("preven=%0d", a.prev(k));
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "first=10\nlast=30\nnext20=30\nprev20=10\nnext15=20\nnextend=0\npreven=0\n");
}

// String-keyed arrays iterate in lexicographic (byte) order (LRM 7.8.2/7.9.3),
// and exists/index/foreach work as for integral keys.
TEST_CASE("assoc string keys, lexicographic foreach") {
    constexpr std::string_view src = R"(
        module m;
            int a[string];
            string s;
            initial begin
                a["bob"] = 1; a["amy"] = 2; a["cat"] = 3; a["ab"] = 4;
                $display("num=%0d ex=%0d exmiss=%0d amy=%0d", a.num(),
                         a.exists("amy"), a.exists("zzz"), a["amy"]);
                foreach (a[s]) $display("s=%s v=%0d", s, a[s]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=4 ex=1 exmiss=0 amy=2\n"
                              "s=ab v=4\ns=amy v=2\ns=bob v=1\ns=cat v=3\n");
}

// A wildcard index (`[*]`, LRM 7.8.1) treats numerically-equal indices of any
// width as the SAME entry, and supports index/num/exists/delete (no ordered
// traversal — there is no key type).
TEST_CASE("assoc wildcard cross-width equality") {
    constexpr std::string_view src = R"(
        module m;
            int a[*];
            initial begin
                a[8'd5]  = 50;
                a[32'd5] = 99;
                a[300]   = 7;
                $display("num=%0d w5=%0d w300=%0d ex5=%0d ex6=%0d",
                         a.num(), a[5], a[300], a.exists(5), a.exists(6));
                a.delete(5);
                $display("afterdel num=%0d ex5=%0d", a.num(), a.exists(5));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=2 w5=99 w300=7 ex5=1 ex6=0\nafterdel num=1 ex5=0\n");
}

// LRM 7.8.1 keeps two different values two entries. A wildcard key is normalized
// to 64 bits, so a 65-bit index whose value differs only above bit 63 aliased the
// value below it (`a[65'h1_0000_0000_0000_0001]` overwrote `a[1]`). Clotho refuses
// an index wider than 64 bits, at the index (docs/TODO.md); a 64-bit index keeps
// every value distinct, including the top bit. Oracle: none; iverilog cannot
// parse an associative array, and the expected values follow from the LRM text.
TEST_CASE("assoc wildcard index: 64 bits stay distinct, wider is refused") {
    CHECK(run_capture(R"(
        module m;
            int a[*];
            initial begin
                a[64'h8000_0000_0000_0001] = 1;
                a[64'h0000_0000_0000_0001] = 2;
                a[64'h8000_0000_0000_0000] = 3;
                $display("num=%0d %0d %0d %0d", a.num(),
                         a[64'h8000_0000_0000_0001], a[1], a[64'h8000_0000_0000_0000]);
            end
        endmodule
    )") == "num=3 1 2 3\n");

    for (const std::string_view stmt : { "a[65'h1_0000_0000_0000_0001] = 1;",
                                         "$display(a.exists(65'h1_0000_0000_0000_0001));",
                                         "a.delete(65'h1_0000_0000_0000_0001);",
                                         "a[\"abcdefghi\"] = 1;" }) {
        CAPTURE(stmt);
        const std::string src = "module m; int a[*]; initial begin " + std::string(stmt) + " end endmodule";
        const LowerResult r   = lower_text(src);
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("a wildcard [*] index of") != std::string::npos);
    }
}

// ---------------------------------------------------------------------------
// Unpacked-struct keys (LRM 7.8.5 "other user-defined types") and class-handle
// keys (LRM 7.8.3). Both fold into the same normalized byte span the integral
// and string keys use: a struct serializes leaf by leaf (never a memcpy of its
// padded storage image), a handle serializes its 64-bit identity word.
// ---------------------------------------------------------------------------

// A struct key orders lexicographically by member in declaration order, with each
// member compared in its own signedness -- the ordering LRM 7.8.5 leaves free.
TEST_CASE("assoc unpacked-struct keys: distinct entries and member-order traversal") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { byte b; int i; } key_t;
            typedef struct { int hi; byte lo; } sk_t;
            int   a [key_t];
            int   s [sk_t];
            key_t k;
            sk_t  sk;
            initial begin
                k = '{8'd1, 100}; a[k] = 11;
                k = '{8'd1, 200}; a[k] = 12;
                k = '{8'd2, 100}; a[k] = 21;
                k = '{8'd1, 100}; a[k] = 99;       // same key: overwrite
                $display("num=%0d get=%0d ex=%0d", a.num(), a[k], a.exists(k));
                k = '{8'd9, 999};
                $display("absent=%0d ex=%0d", a[k], a.exists(k));
                foreach (a[kk]) $display("k b=%0d i=%0d v=%0d", kk.b, kk.i, a[kk]);
                k = '{8'd1, 200}; a.delete(k);
                $display("del num=%0d ex=%0d", a.num(), a.exists(k));
                sk = '{-5, 8'd1}; s[sk] = 1;
                sk = '{3, 8'd1};  s[sk] = 2;
                sk = '{-5, 8'd7}; s[sk] = 3;
                foreach (s[x]) $display("s hi=%0d lo=%0d v=%0d", x.hi, x.lo, s[x]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=3 get=99 ex=1\n"
                              "absent=0 ex=0\n"
                              "k b=1 i=100 v=99\n"
                              "k b=1 i=200 v=12\n"
                              "k b=2 i=100 v=21\n"
                              "del num=2 ex=0\n"
                              "s hi=-5 lo=1 v=1\n"
                              "s hi=-5 lo=7 v=3\n"
                              "s hi=3 lo=1 v=2\n");
}

// Nesting composes: a struct member, a fixed unpacked array member, and the
// first/next readout writing a whole struct key variable back.
TEST_CASE("assoc struct keys: nested struct, array member, traversal readout") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { byte b; int i; } inner_t;
            typedef struct { inner_t in; logic [3:0] tag; } nest_t;
            typedef struct { int a [0:1]; byte b; } witharr_t;
            int       n [nest_t];
            int       w [witharr_t];
            nest_t    nk;
            witharr_t wk;
            initial begin
                nk = '{'{8'd1, 10}, 4'h2}; n[nk] = 1;
                nk = '{'{8'd1, 11}, 4'h2}; n[nk] = 2;
                nk = '{'{8'd1, 10}, 4'h3}; n[nk] = 3;
                $display("nnum=%0d", n.num());
                foreach (n[k]) $display("n b=%0d i=%0d tag=%0h v=%0d", k.in.b, k.in.i, k.tag, n[k]);
                if (n.first(nk)) $display("first b=%0d i=%0d tag=%0h", nk.in.b, nk.in.i, nk.tag);
                if (n.next(nk))  $display("next  b=%0d i=%0d tag=%0h", nk.in.b, nk.in.i, nk.tag);
                if (n.last(nk))  $display("last  b=%0d i=%0d tag=%0h", nk.in.b, nk.in.i, nk.tag);
                wk = '{'{1, 2}, 8'd7}; w[wk] = 10;
                wk = '{'{1, 3}, 8'd7}; w[wk] = 20;
                foreach (w[k]) $display("w a0=%0d a1=%0d b=%0d v=%0d", k.a[0], k.a[1], k.b, w[k]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "nnum=3\n"
                              "n b=1 i=10 tag=2 v=1\n"
                              "n b=1 i=10 tag=3 v=3\n"
                              "n b=1 i=11 tag=2 v=2\n"
                              "first b=1 i=10 tag=2\n"
                              "next  b=1 i=10 tag=3\n"
                              "last  b=1 i=11 tag=2\n"
                              "w a0=1 a1=2 b=7 v=10\n"
                              "w a0=1 a1=3 b=7 v=20\n");
}

// A `'{...}` pattern is a legal key expression: it has no storage of its own, so
// it is staged into a canonical temp before serialization.
TEST_CASE("assoc struct key from an assignment pattern, and a struct value") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { byte b; int i; } key_t;
            typedef struct { int x; logic [7:0] y; } val_t;
            val_t a [key_t];
            key_t k;
            val_t v;
            initial begin
                a['{8'd3, 30}] = '{7, 8'h55};
                k = '{8'd3, 30};
                v = a[k];
                $display("num=%0d x=%0d y=%0h", a.num(), v.x, v.y);
                a[k].x = 8;
                $display("upd x=%0d", a[k].x);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=1 x=7 y=55\n"
                              "upd x=8\n");
}

// A class-handle key is the handle's identity (LRM 7.8.3): distinct objects are
// distinct keys, `null` is a valid key, and an index of a DERIVED class is legal.
// The traversal order is "deterministic but arbitrary" per 7.8.3 -- it is handle
// order here -- so this checks order-independent facts only.
TEST_CASE("assoc class-handle keys: identity, null, derived index, traversal") {
    constexpr std::string_view src = R"(
        module m;
            class B; int id; endclass
            class D extends B; int extra; endclass
            string a [B];
            B      b1, b2, kb;
            D      d1;
            int    seen, sum;
            initial begin
                b1 = new; b1.id = 1;
                b2 = new; b2.id = 2;
                d1 = new; d1.id = 3;
                a[b1] = "one"; a[b2] = "two"; a[d1] = "three"; a[null] = "nul";
                $display("num=%0d one=%s two=%s three=%s nul=%s",
                         a.num(), a[b1], a[b2], a[d1], a[null]);
                $display("ex=%0d exnull=%0d", a.exists(b1), a.exists(null));
                a[b1] = "uno";
                $display("ovw=%s num=%0d", a[b1], a.num());
                // Order-independent: every entry is visited exactly once. A `?:` is
                // avoided on purpose -- both arms may be evaluated, and one of the
                // keys is null.
                seen = 0; sum = 0;
                if (a.first(kb)) begin
                    seen = seen + 1;
                    if (kb == null) sum = sum + 100; else sum = sum + kb.id;
                    while (a.next(kb)) begin
                        seen = seen + 1;
                        if (kb == null) sum = sum + 100; else sum = sum + kb.id;
                    end
                end
                $display("seen=%0d sum=%0d", seen, sum);
                a.delete(null);
                $display("del num=%0d exnull=%0d b1=%s", a.num(), a.exists(null), a[b1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=4 one=one two=two three=three nul=nul\n"
                              "ex=1 exnull=1\n"
                              "ovw=uno num=4\n"
                              "seen=4 sum=106\n"
                              "del num=3 exnull=0 b1=uno\n");
}

// LRM 7.8.4 / 7.8.5: an index that is or contains an x/z bit is INVALID, and
// 7.8.6 makes a read of an invalid index return the element default (creating
// nothing) and a write no-op. Clotho used to normalize the must plane, so `a['x]`
// silently aliased `a[0]`.
TEST_CASE("assoc invalid (x/z) key: read defaults, write drops, exists is 0") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { logic [3:0] n; logic [7:0] w; } k4_t;
            int     ik [integer];
            int     sk [k4_t];
            integer xi;
            logic [3:0] zi;
            k4_t    k;
            initial begin
                xi = 'x; ik[xi] = 5;                  // dropped
                ik[0] = 7;
                $display("i num=%0d xrd=%0d zero=%0d ex=%0d", ik.num(), ik[xi], ik[0], ik.exists(xi));
                zi = 4'bz01; ik[zi] = 6;              // dropped (z is invalid too)
                $display("z num=%0d", ik.num());
                k = '{4'h3, 8'h55}; sk[k] = 7;
                $display("s num=%0d ok=%0d", sk.num(), sk[k]);
                k = '{4'hx, 8'h55}; sk[k] = 9;        // dropped: a member is x
                $display("s xnum=%0d xrd=%0d ex=%0d", sk.num(), sk[k], sk.exists(k));
                sk.delete(k);                          // no-op, not a wild delete
                $display("s del=%0d", sk.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "i num=1 xrd=0 zero=7 ex=0\n"
                              "z num=1\n"
                              "s num=1 ok=7\n"
                              "s xnum=1 xrd=0 ex=0\n"
                              "s del=1\n");
}

// P4b: a LITERAL x/z key (`a[8'hxx]`) reaches a separate code path from a
// runtime x/z variable (the test above) -- slang/LLVM constant-fold its
// unknown-bit plane to a compile-time TRUE, and the guard used to treat
// "the unknown-ness is a compile-time Constant" as synonymous with
// "statically valid" without checking WHICH constant, so
// `a[8'hxx] = 7; a[8'hzz] = 8;` silently merged into one entry (both
// normalize to the same all-zero must-plane span) instead of dropping both.
TEST_CASE("assoc invalid (x/z) key: a literal key drops too, not just a runtime one") {
    constexpr std::string_view src = R"(
        module m;
            int a [integer];
            initial begin
                a[32'hxxxxxxxx] = 7;
                a[32'hzzzzzzzz] = 8;
                $display("num=%0d", a.num());
                a[0] = 9;
                $display("num2=%0d get=%0d", a.num(), a[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=0\nnum2=1 get=9\n");
}

// LRM 7.8.4 / 7.8.6: "A 4-state index expression containing x or z is invalid", whatever the
// index type the expression is cast to. A cast to a 2-state index type, or to a narrower one,
// used to drop the x and z bits before the key was tested, so `a[x]` silently named an entry
// that the bits' 0s made up: entry 0, or entry 9 for `4'b1x01` -- read, written, incremented,
// found by `exists`, removed by `delete` and bound to a `ref` argument alike. The expression as
// written is tested, so an x or z bit that the cast drops (the high half of a 64-bit index
// into an `int` array) counts too. A read yields the entry's default, and nothing is written or
// allocated (7.8.6, 7.8.7). iverilog 13 cannot parse an associative array: derived from the
// clauses, with `an` (a 4-state index of the type's own width, always invalid) as the control.
TEST_CASE("assoc invalid (x/z) index: the cast to a 2-state or narrower index type does not hide it") {
    constexpr std::string_view src = R"(
        module m;
            int          ai [int];
            int          an [integer];
            int          ab [byte];
            int          aw [bit [39:0]];
            int          ax [bit [99:0]];
            int          al [longint];
            integer      k;
            logic [3:0]  p;
            logic [7:0]  x8;
            logic [15:0] w16;
            logic [39:0] x40;
            logic [63:0] x64;
            logic [99:0] x100;
            task automatic bump(ref int r);
                r = r + 100;
            endtask
            initial begin
                ai[0] = 7; ai[9] = 5; an[0] = 7; ab[0] = 7; aw[0] = 7; ax[0] = 7; al[0] = 7;
                k = 'x;
                p = 4'b1x01;
                x8 = 8'bx;
                w16 = {8'bx, 8'd0};
                x40 = 40'bx;
                x64 = {32'bx, 32'd0};
                x100 = {1'bx, 99'd0};
                $display("rd %0d %0d %0d %0d %0d", ai[k], an[k], ai[p], ai[x8], ai[x64]);
                $display("rd %0d %0d %0d %0d %0d", ab[x8], ab[w16], aw[x40], ax[x100], al[x64]);
                ai[k] = 1; an[k] = 1; ai[p] = 1; ai[x8] = 1; ai[x64] = 1;
                ab[x8] = 1; ab[w16] = 1; aw[x40] = 1; ax[x100] = 1; al[x64] = 1;
                $display("wr %0d %0d %0d %0d %0d %0d %0d, %0d %0d", ai.num(), an.num(), ab.num(), aw.num(),
                         ax.num(), al.num(), ai[0], ai[9], ab[0]);
                ai[k] += 5; ai[k]++; an[k] += 5; ai[p] -= 3; --ai[x8]; ai[x64] *= 2; ab[w16] += 1;
                $display("cp %0d %0d %0d, %0d %0d %0d", ai.num(), an.num(), ab.num(), ai[0], ai[9], ab[0]);
                $display("ex %0d %0d %0d %0d %0d %0d", ai.exists(k), an.exists(k), ai.exists(p),
                         ai.exists(x8), ai.exists(x64), ab.exists(w16));
                ai.delete(k); an.delete(k); ai.delete(p); ai.delete(x8); ai.delete(x64); ab.delete(w16);
                $display("del %0d %0d %0d, %0d %0d %0d", ai.num(), an.num(), ab.num(), ai[0], ai[9], ab[0]);
                bump(ai[k]); bump(an[k]); bump(ai[p]); bump(ab[w16]);
                $display("ref %0d %0d %0d, %0d %0d %0d", ai.num(), an.num(), ab.num(), ai[0], ai[9], ab[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "rd 0 0 0 0 0\n"
                              "rd 0 0 0 0 0\n"
                              "wr 2 1 1 1 1 1 7, 5 7\n"
                              "cp 2 1 1, 7 5 7\n"
                              "ex 0 0 0 0 0 0\n"
                              "del 2 1 1, 7 5 7\n"
                              "ref 2 1 1, 7 5 7\n");
}

// A 4-state index that holds no x or z bit is an index like any other, through the cast to a
// 2-state or narrower index type: a negative value keeps its sign when the expression is signed
// and is narrower than the index, an unsigned one does not, a 64-bit one is cut to the width of
// an `int` and a 16-bit one to that of a `byte`, and a wide one names the entry that a 2-state
// index of the same value does.
TEST_CASE("assoc 4-state index without an x or z bit names the entry of its value through the cast") {
    constexpr std::string_view src = R"(
        module m;
            int          ai [int];
            int          ab [byte];
            int          ax [bit [99:0]];
            integer      kv;
            logic [3:0]  p9;
            logic signed [7:0] s8;
            logic [7:0]  u8;
            logic [63:0] v64;
            logic [15:0] w200;
            logic [99:0] v100;
            initial begin
                ai[9] = 5; ai[-3] = 11; ai[253] = 12; ab[-56] = 6; ax[100'd5 << 70] = 3;
                kv = -3; p9 = 4'b1001; s8 = -3; u8 = 8'd253; v64 = 64'd9; w200 = 16'd200; v100 = 100'd5 << 70;
                $display("%0d %0d %0d %0d %0d %0d %0d", ai[kv], ai[p9], ai[s8], ai[u8], ai[v64], ab[w200], ax[v100]);
                ai[kv] = 21; ai[u8] += 1; ab[w200]++; ax[v100] = 4;
                $display("%0d %0d %0d %0d %0d %0d %0d", ai.num(), ab.num(), ax.num(), ai[-3], ai[253], ab[-56],
                         ax[100'd5 << 70]);
                $display("%0d %0d %0d", ai.exists(kv), ai.exists(u8), ab.exists(w200));
                ai.delete(kv); ai.delete(u8); ab.delete(w200);
                $display("%0d %0d", ai.num(), ab.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "11 5 11 12 5 6 3\n"
                              "3 1 1 21 13 7 4\n"
                              "1 1 1\n"
                              "1 0\n");
}

// The same rule for a literal with an x or z bit, which slang casts to the index type as it does
// an expression, and for the places a key reaches that are not a plain element: the entry of an
// array of queues or of structs, a nested array, an intra-assignment delay, a condition and a
// concatenation. Each is a read or a write of an invalid index (7.8.6): the default, no entry.
TEST_CASE("assoc invalid (x/z) index: literals, queue and struct entries and nested arrays") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int x; int y; } xy_t;
            int    ai [int];
            int    aq [int][$];
            xy_t   as [int];
            int    n2 [int][int];
            integer k;
            logic [7:0] k8;
            initial begin
                k = 'x; k8 = 8'bx;
                ai[0] = 7; ai[1] = 8;
                ai[32'hxxxxxxxx] = 1; ai[32'hzzzzzzzz] = 2; ai['x] = 3; ai[4'b00x1] = 4; ai[4'bz001] = 5;
                $display("n=%0d a0=%0d a1=%0d", ai.num(), ai[0], ai[1]);
                $display("rd %0d %0d %0d %0d", ai[32'hxxxxxxxx], ai['x], ai[4'b00x1], ai.exists('x));
                ai.delete('x);
                ai.delete(4'b00x1);
                $display("n=%0d", ai.num());
                ai[k] = #1 9;
                $display("ia %0d %0d", ai.num(), ai[0]);
                aq[0].push_back(3); as[0] = '{1, 2}; n2[0][0] = 4;
                aq[k].push_back(1); aq[k8].push_back(2);
                $display("aq %0d %0d %0d", aq.num(), aq[0].size(), aq[k].size());
                as[k].x = 9; as[k8].y = 8;
                $display("as %0d %0d %0d %0d", as.num(), as[0].x, as[0].y, as[k].x);
                n2[k][0] = 1; n2[0][k] = 2; n2[k8][k] = 3;
                $display("n2 %0d %0d %0d %0d", n2.num(), n2[0].num(), n2[k][0], n2[0][k]);
                $display("%0d %h", (ai[k] == 0) ? 1 : 2, {ai[k8][3:0], 4'hf});
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=2 a0=7 a1=8\n"
                              "rd 0 0 0 0\n"
                              "n=2\n"
                              "ia 2 7\n"
                              "aq 1 1 0\n"
                              "as 1 1 2 0\n"
                              "n2 1 1 0 0\n"
                              "1 0f\n");
}

// The warning 7.8.6 asks for is the one every invalid-index report is: `--sanitize=bounds`
// (P4b). An index the cast to a 2-state type would have hidden
// reports like a 4-state index of the type's own width does: a read once, a write once and a
// read-modify-write twice; `exists` and `delete` of such an index say nothing (7.9.2).
TEST_CASE("assoc invalid (x/z) index into a 2-state index type warns under --sanitize=bounds") {
    constexpr std::string_view src = R"(
        module m;
            int     ai [int];
            integer k;
            initial begin
                ai[0] = 7;
                k = 'x;
                $display("rd=%0d", ai[k]);
                ai[k] = 5;
                ai[k] += 1;
                $display("ex=%0d", ai.exists(k));
                ai.delete(k);
                $display("num=%0d ai0=%0d", ai.num(), ai[0]);
            end
        endmodule
    )";
    std::string        err;
    ir::SimulationConfig config;
    config.sanitizers = static_cast<uint32_t>(ir::Sanitizer::Bounds);
    CHECK(run_capture_err(src, config, err) == "rd=0\nex=0\nnum=1 ai0=7\n");
    CHECK(count_substr(err, "warning: associative array key is invalid (x or z)") == 4);
    CHECK(count_substr(err, "note: read of ") == 2);
    CHECK(count_substr(err, "note: write to ") == 2);
}

// Keys are owned by the map, so a struct-keyed array deep-copies like any other.
TEST_CASE("assoc struct-keyed deep copy independence") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { byte b; int i; } key_t;
            int   a [key_t];
            int   c [key_t];
            key_t k;
            initial begin
                k = '{8'd1, 10}; a[k] = 1;
                k = '{8'd2, 20}; a[k] = 2;
                c = a;
                k = '{8'd1, 10}; c[k] = 111;
                k = '{8'd3, 30}; c[k] = 3;
                $display("a=%0d c=%0d", a.num(), c.num());
                k = '{8'd1, 10}; $display("a1=%0d c1=%0d", a[k], c[k]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a=2 c=3\n"
                              "a1=1 c1=111\n");
}

// A handle beside a variable-length member in one key: two keys are the same entry
// exactly when the handles are identical and the strings equal, a null handle is a
// key like any other, and traversal hands the handle back usable.
TEST_CASE("assoc: a struct key holding a class handle and a string") {
    constexpr std::string_view src = R"(
        module m;
            class C; int x; endclass
            typedef struct { C h; string s; } k_t;
            int a [k_t];
            initial begin
                C   p, q;
                k_t k;
                int sum;
                p = new; p.x = 10;
                q = new; q.x = 20;
                k.h = p; k.s = "one";   a[k] = 1;
                k.h = p; k.s = "two";   a[k] = 2;
                k.h = q; k.s = "one";   a[k] = 3;
                k.h = p; k.s = "one";   a[k] = a[k] + 100;
                k.h = null; k.s = "one"; a[k] = 4;
                $display("num=%0d", a.num());
                k.h = p; k.s = "one";
                $display("p-one=%0d", a[k]);
                k.h = q; k.s = "two";
                $display("q-two exists=%0d", a.exists(k));
                sum = 0;
                if (a.first(k)) begin
                    do sum = sum + (k.h == null ? 0 : k.h.x) * a[k]; while (a.next(k));
                end
                $display("sum=%0d", sum);
                k.h = p; k.s = "two";
                a.delete(k);
                $display("num=%0d", a.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=4\np-one=101\nq-two exists=0\nsum=1090\nnum=3\n");
}

// The order of handle keys. The LRM leaves it to the implementation, and here it
// is the order in which the objects were first numbered, which for these is when
// each first became a key: a key is the object's identity number, not its address,
// so the order does not depend on where the allocator put an object and is the
// same in every run. An object keeps its number for as long as it lives, so
// deleting and re-inserting a key puts it back where it was. Events order the same
// way, and inside an aggregate key a handle orders as a member in its place: null
// first, then by number, then by what follows.
TEST_CASE("assoc: handle keys iterate in the order their objects were first numbered") {
    constexpr std::string_view src = R"(
        module m;
            class C; int x; endclass
            typedef struct { C h; int i; } k_t;
            int by_obj [C];
            int by_ev  [event];
            int by_agg [k_t];
            initial begin
                C     h[6];
                event ev[4];
                k_t   k;
                foreach (h[i]) begin
                    h[i]   = new;
                    h[i].x = i;
                end
                by_obj[h[3]] = 1; by_obj[h[0]] = 2; by_obj[h[5]] = 3; by_obj[h[1]] = 4;
                foreach (by_obj[c]) $write("%0d ", c.x);
                $display;
                by_obj.delete(h[0]);
                by_obj[h[4]] = 5;
                by_obj[h[0]] = 6;
                foreach (by_obj[c]) $write("%0d ", c.x);
                $display;
                by_ev[ev[2]] = 2; by_ev[ev[0]] = 0; by_ev[ev[3]] = 3; by_ev[ev[1]] = 1;
                foreach (by_ev[e]) $write("%0d ", by_ev[e]);
                $display;
                k.h = h[5]; k.i = 2; by_agg[k] = 52;
                k.h = h[3]; k.i = 9; by_agg[k] = 39;
                k.h = h[5]; k.i = 1; by_agg[k] = 51;
                k.h = null; k.i = 7; by_agg[k] = 7;
                foreach (by_agg[a]) $write("%0d ", by_agg[a]);
                $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 0 5 1 \n3 0 5 1 4 \n2 0 3 1 \n7 39 51 52 \n");
}

// P0-P3 phases admit every LRM 7.8.5 index type;
// what remains here is one non-lvalue-expression corner.
TEST_CASE("assoc key types Clotho still refuses loudly") {
    SUBCASE("dynamic-array key from a non-lvalue expression") {
        const LowerResult r = lower_text(R"(
            module m;
                typedef int d_t[];
                int a [d_t];
                function d_t f(); f = '{1, 2}; endfunction
                initial a[f()] = 1;
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("non-variable dynamic-array") != std::string::npos);
    }
}

// P3: an associative-array leaf, or a bare
// associative array itself, as a key -- completing LRM 7.8.5's own motivating
// example. Count-prefixed `(key, value)` pairs in the nested map's own
// sorted-key order, so two equal-content maps produce identical bytes
// regardless of insertion order (canonical, or key equality would break).
TEST_CASE("assoc associative-array keys") {
    // The LRM 7.8.5 example verbatim: `typedef struct { byte B; int I[*]; }
    // Unpkt; int array_name [Unpkt];` -- a wildcard-indexed nested assoc member.
    SUBCASE("LRM 7.8.5's own example: struct with a wildcard-indexed assoc member") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { byte B; int I[*]; } Unpkt;
                int array_name [Unpkt];
                Unpkt k;
                initial begin
                    k.B = 8'd1;
                    k.I.delete(); k.I[10] = 100; k.I[20] = 200;
                    array_name[k] = 999;
                    $display("num=%0d get=%0d", array_name.num(), array_name[k]);
                    k.I[20] = 201;  // different content: a different key
                    $display("num2=%0d ex=%0d", array_name.num(), array_name.exists(k));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=1 get=999\n"
                                  "num2=1 ex=0\n");
    }
    SUBCASE("struct key with a non-wildcard nested assoc member: put/get/exists/num") {
        constexpr std::string_view src = R"(
            module m;
                typedef int im_t[int];
                typedef struct { byte B; im_t I; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k.B = 1; k.I.delete(); k.I[10] = 1; k.I[20] = 2;
                    a[k] = 100;
                    k.B = 2; k.I.delete(); k.I[5] = 9;
                    a[k] = 200;
                    $display("num=%0d", a.num());
                    k.B = 1; k.I.delete(); k.I[10] = 1; k.I[20] = 2;
                    $display("get=%0d ex=%0d", a[k], a.exists(k));
                    k.I.delete(); k.I[10] = 1; k.I[20] = 999;  // one value differs
                    $display("absent=%0d ex=%0d", a[k], a.exists(k));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\n"
                                  "get=100 ex=1\n"
                                  "absent=0 ex=0\n");
    }
    // foreach traversal and first/next readout MATERIALIZE a fresh nested assoc
    // handle per key variable write, put_ptr-ing each decoded (key, value) pair.
    SUBCASE("foreach and first/next traversal readout, nested foreach into the assoc member") {
        constexpr std::string_view src = R"(
            module m;
                typedef int im_t[int];
                typedef struct { byte B; im_t I; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k.B = 1; k.I.delete(); k.I[10] = 1; k.I[20] = 2;
                    a[k] = 100;
                    k.B = 2; k.I.delete(); k.I[5] = 9;
                    a[k] = 200;
                    foreach (a[kk]) begin
                        $write("B=%0d I=", kk.B);
                        foreach (kk.I[idx]) $write("%0d:%0d,", idx, kk.I[idx]);
                        $display(" v=%0d", a[kk]);
                    end
                    void'(a.first(k));
                    $write("first B=%0d I=", k.B);
                    foreach (k.I[idx]) $write("%0d:%0d,", idx, k.I[idx]);
                    $display("");
                end
            endmodule
        )";
        CHECK(run_capture(src) == "B=1 I=10:1,20:2, v=100\n"
                                  "B=2 I=5:9, v=200\n"
                                  "first B=1 I=10:1,20:2,\n");
    }
    // A string-keyed nested assoc member exercises P1+P3 composed together
    // (the nested map's OWN key normalizes via the bare, unprefixed string
    // encoding, copied verbatim -- the one leaf kind with no self-delimiting
    // encoding of its own, which is why the pair wrapper always length-prefixes
    // the key half regardless of the nested key's own shape).
    SUBCASE("string-keyed nested assoc member") {
        constexpr std::string_view src = R"(
            module m;
                typedef int sk_t[string];
                int a [sk_t];
                sk_t k;
                initial begin
                    k.delete(); k["x"] = 1; k["y"] = 2;
                    a[k] = 42;
                    k.delete(); k["x"] = 1;
                    a[k] = 43;
                    $display("num=%0d", a.num());
                    foreach (a[kk]) begin
                        $write("k=");
                        foreach (kk[s]) $write("%s:%0d,", s, kk[s]);
                        $display(" v=%0d", a[kk]);
                    end
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nk=x:1, v=43\nk=x:1,y:2, v=42\n");
    }
    // A bare associative array as the key itself (not nested in a struct).
    SUBCASE("a bare associative array as the key itself") {
        constexpr std::string_view src = R"(
            module m;
                typedef int am_t[int];
                int a [am_t];
                am_t m1, m2;
                initial begin
                    m1.delete(); m1[1] = 10; m1[2] = 20;
                    a[m1] = 100;
                    m2.delete(); m2[1] = 10;
                    a[m2] = 200;
                    $display("num=%0d", a.num());
                    m1.delete(); m1[1] = 10; m1[2] = 20;
                    $display("get=%0d", a[m1]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nget=100\n");
    }
}

// P2: a queue / dynamic-array leaf, or a bare queue /
// dynamic array itself, as a key. Count-prefixed (u32 be count || each element
// recursively normalized in the container's own order -- its identity per
// LRM 11.4.5 / 7.10), so it composes with P1's string leaves and nests to any
// depth (a queue of queues, a queue of structs holding strings, ...).
TEST_CASE("assoc queue / dynamic-array keys") {
    SUBCASE("struct key with a queue member: put/get/exists/num/overwrite") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { int q[$]; int i; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k.q = '{1, 2, 3}; k.i = 5; a[k] = 100;
                    k.q = '{1, 2};    k.i = 5; a[k] = 200;
                    $display("num=%0d", a.num());
                    k.q = '{1, 2, 3}; k.i = 5;
                    $display("get=%0d ex=%0d", a[k], a.exists(k));
                    k.q = '{1, 2, 3}; k.i = 5; a[k] = 999;  // same key: overwrite
                    $display("num2=%0d get2=%0d", a.num(), a[k]);
                    k.q = '{9, 9};
                    $display("absent=%0d ex=%0d", a[k], a.exists(k));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\n"
                                  "get=100 ex=1\n"
                                  "num2=2 get2=999\n"
                                  "absent=0 ex=0\n");
    }
    // Injectivity: a raw (unprefixed) concatenation of two queues' elements
    // would let {1,2},{3} collide with {1},{2,3}; the count prefix keeps them
    // two distinct entries the same way P1's string length prefix does.
    SUBCASE("injectivity: {1,2},{3} and {1},{2,3} are distinct entries") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { int a[$]; int b[$]; } k_t;
                int m1 [k_t];
                k_t k;
                initial begin
                    k.a = '{1, 2}; k.b = '{3};
                    m1[k] = 1;
                    k.a = '{1}; k.b = '{2, 3};
                    m1[k] = 2;
                    $display("num=%0d", m1.num());
                    k.a = '{1, 2}; k.b = '{3};
                    $display("v1=%0d", m1[k]);
                    k.a = '{1}; k.b = '{2, 3};
                    $display("v2=%0d", m1[k]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nv1=1\nv2=2\n");
    }
    // foreach traversal and first/next readout MATERIALIZE a fresh queue handle
    // per key variable write -- the denormalizer's biggest piece of new code.
    SUBCASE("foreach and first/next traversal readout, including an empty queue") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { int q[$]; int i; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k.q = '{9};    k.i = 1; a[k] = 1;
                    k.q = '{1,2,3}; k.i = 5; a[k] = 2;
                    k.q = '{};      k.i = 0; a[k] = 3;
                    foreach (a[kk]) begin
                        $write("i=%0d q=", kk.i);
                        foreach (kk.q[j]) $write("%0d,", kk.q[j]);
                        $display(" v=%0d", a[kk]);
                    end
                    void'(a.first(k));
                    $display("first i=%0d qlen=%0d", k.i, k.q.size());
                    void'(a.last(k));
                    $display("last  i=%0d qlen=%0d q0=%0d", k.i, k.q.size(), k.q[0]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "i=0 q= v=3\n"
                                  "i=1 q=9, v=1\n"
                                  "i=5 q=1,2,3, v=2\n"
                                  "first i=0 qlen=0\n"
                                  "last  i=5 qlen=3 q0=1\n");
    }
    // A queue itself is the key (not nested in a struct); the frontend routes it
    // through materialize_queue_rvalue instead of the struct aggregate-temp path.
    SUBCASE("a bare queue as the key itself") {
        constexpr std::string_view src = R"(
            module m;
                typedef int q_t[$];
                int a [q_t];
                q_t q1, q2;
                initial begin
                    q1 = '{1, 2, 3}; a[q1] = 10;
                    q2 = '{4, 5};    a[q2] = 20;
                    $display("num=%0d", a.num());
                    q1 = '{1, 2, 3};
                    $display("get=%0d", a[q1]);
                    foreach (a[k]) begin
                        $write("k=");
                        foreach (k[j]) $write("%0d,", k[j]);
                        $display("");
                    end
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nget=10\nk=4,5,\nk=1,2,3,\n");
    }
    // A dynamic-array member (the other P2 container kind).
    SUBCASE("struct key with a dynamic-array member") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { int d[]; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k.d = '{7, 8, 9}; a[k] = 1;
                    k.d = '{7, 8};    a[k] = 2;
                    $display("num=%0d", a.num());
                    k.d = '{7, 8, 9};
                    $display("get=%0d", a[k]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nget=1\n");
    }
    // Composability: a queue of strings (P1 + P2 together), and a queue of
    // queues (P2 nested inside itself).
    SUBCASE("nesting: queue of strings, queue of queues") {
        constexpr std::string_view src = R"(
            module m;
                typedef string qs_t[$];
                int a [qs_t];
                qs_t q1;
                typedef int qq_t[$][$];
                int b [qq_t];
                qq_t q2;
                initial begin
                    q1 = '{"foo", "bar"}; a[q1] = 1;
                    q1 = '{"foo"};        a[q1] = 2;
                    $display("num=%0d", a.num());
                    q1 = '{"foo", "bar"};
                    $display("get=%0d", a[q1]);

                    q2 = '{ '{1, 2}, '{3} };
                    b[q2] = 42;
                    q2 = '{ '{1, 2}, '{3} };
                    $display("qq num=%0d get=%0d", b.num(), b[q2]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nget=1\nqq num=1 get=42\n");
    }
    // A class handle nested only through FIXED (non-variable) struct members is
    // unaffected by the variable-key GC-safety guard, and stays GC-traced
    // (regression pin: heavy allocation churn around the live key).
    SUBCASE("class handle in a fixed key survives GC churn") {
        constexpr std::string_view src = R"(
            module m;
                class C; int x; endclass
                typedef struct { C h; byte b; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    for (int i = 0; i < 200; i++) begin
                        automatic C junk = new;
                        junk.x = i;
                    end
                    k.h = new; k.h.x = 42; k.b = 1;
                    a[k] = 100;
                    for (int i = 0; i < 200; i++) begin
                        automatic C junk = new;
                        junk.x = i;
                    end
                    $display("num=%0d get=%0d x=%0d", a.num(), a[k], k.h.x);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=1 get=100 x=42\n");
    }
}

// P1: a string leaf inside a struct/array key. The
// key type is classified fixed vs variable at lowering (AssocKeyInfo::is_variable);
// a variable key's string leaf is length-prefixed (u32 be length || bytes) rather
// than raw-concatenated, which is what makes it injective -- two leaves of
// different lengths whose bytes happen to concatenate identically must still be
// two distinct entries.
TEST_CASE("assoc struct key with a string member") {
    SUBCASE("put/get/exists/num, distinct entries, overwrite") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { string s; int i; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k = '{"ab", 1}; a[k] = 11;
                    k = '{"c",  1}; a[k] = 12;
                    $display("num=%0d", a.num());
                    k = '{"ab", 1};
                    $display("get=%0d ex=%0d", a[k], a.exists(k));
                    k = '{"ab", 1}; a[k] = 99;      // same key: overwrite
                    $display("num2=%0d get2=%0d", a.num(), a[k]);
                    k = '{"zz", 9};
                    $display("absent=%0d ex=%0d", a[k], a.exists(k));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\n"
                                  "get=11 ex=1\n"
                                  "num2=2 get2=99\n"
                                  "absent=0 ex=0\n");
    }
    // The design doc's motivating injectivity pin: raw concatenation of
    // {"ab","c"} and {"a","bc"} collides ("abc" both ways); length-prefixing
    // must keep them two distinct entries.
    SUBCASE("injectivity: {ab,c} and {a,bc} are distinct entries") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { string a; string b; } k_t;
                int m1 [k_t];
                k_t k;
                initial begin
                    k = '{"ab", "c"}; m1[k] = 1;
                    k = '{"a", "bc"}; m1[k] = 2;
                    $display("num=%0d", m1.num());
                    k = '{"ab", "c"}; $display("v1=%0d", m1[k]);
                    k = '{"a", "bc"}; $display("v2=%0d", m1[k]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nv1=1\nv2=2\n");
    }
    // foreach traversal, and first/next readout writing a whole struct key
    // variable back (denormalize_variable_agg_key) -- LRM 7.9.3/7.9.4.
    SUBCASE("foreach and first/next traversal readout") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { string s; int i; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k = '{"ab", 1}; a[k] = 1;
                    k = '{"c",  1}; a[k] = 2;
                    k = '{"",   9}; a[k] = 3;
                    foreach (a[kk]) $display("s=%s i=%0d v=%0d", kk.s, kk.i, a[kk]);
                    void'(a.first(k));
                    $display("first s=%s i=%0d", k.s, k.i);
                    void'(a.next(k));
                    $display("next  s=%s i=%0d", k.s, k.i);
                    void'(a.last(k));
                    $display("last  s=%s i=%0d", k.s, k.i);
                end
            endmodule
        )";
        // Length-prefixed ordering: "" (len 0) < "c" (len 1) < "ab" (len 2).
        CHECK(run_capture(src) == "s= i=9 v=3\n"
                                  "s=c i=1 v=2\n"
                                  "s=ab i=1 v=1\n"
                                  "first s= i=9\n"
                                  "next  s=c i=1\n"
                                  "last  s=ab i=1\n");
    }
    // Stability rule (LRM 7.8.5's fourth bullet): traversing twice with no
    // insert/delete between yields identical order.
    SUBCASE("traversal order is stable across repeated traversals") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { string s; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k.s = "zzz"; a[k] = 1;
                    k.s = "a";   a[k] = 2;
                    k.s = "mm";  a[k] = 3;
                    foreach (a[kk]) $display("%s", kk.s);
                    foreach (a[kk]) $display("%s", kk.s);
                end
            endmodule
        )";
        // Length-prefixed ordering is deterministic ("a" len 1 < "mm"/"zzz" len 2,
        // tied at length so insertion-independent byte order breaks the tie); the
        // same order must repeat verbatim on the second, insert/delete-free pass.
        const std::string out = run_capture(src);
        REQUIRE(out.size() % 2 == 0);
        CHECK(out.substr(0, out.size() / 2) == out.substr(out.size() / 2));
    }
    // Value semantics: the source struct's string member is copied INTO the key
    // at insert time. Mutating the source afterward must not move the entry.
    SUBCASE("key value is copied at insert; later source mutation does not move it") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { string s; int i; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    k = '{"orig", 1};
                    a[k] = 42;
                    k.s = "mutated";
                    $display("num=%0d origex=%0d mutex=%0d", a.num(), a.exists('{"orig", 1}), a.exists(k));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=1 origex=1 mutex=0\n");
    }
    // A compound read-modify-write (`a[k] += ...`) resolves the SAME deferred
    // key TWICE (get_ptr then put_ptr), with the RHS's own assoc access
    // evaluated in between -- exactly the interleaving that would corrupt a key
    // span cached across the two resolutions (assoc_elem_lvalue normalizes it
    // fresh each time instead).
    SUBCASE("compound assignment resolves the key twice, safely, around another key build") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { string s; int i; } k_t;
                int a [k_t];
                int b [k_t];
                k_t k1, k2;
                initial begin
                    k1 = '{"foo", 1};
                    k2 = '{"barbaz", 2};
                    a[k1] = 10;
                    b[k2] = 5;
                    a[k1] += b[k2];
                    $display("a=%0d", a[k1]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "a=15\n");
    }
    // The mark/pop scratch must not leak or corrupt across many sequential
    // variable-key builds in a loop.
    SUBCASE("many distinct variable keys built in a loop") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { string s; int i; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    for (int idx = 0; idx < 200; idx++) begin
                        k.s = $sformatf("key%0d", idx);
                        k.i = idx;
                        a[k] = idx * 2;
                    end
                    $display("num=%0d", a.num());
                    k.s = "key100"; k.i = 100;
                    $display("get=%0d", a[k]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=200\nget=200\n");
    }
}

// P0: chandle / event / virtual-interface / unpacked-
// union keys. All four already lower to a flat handle-shaped or is_packed integral
// value in the type pool, so admitting them needed no new backend machinery -- see
// the widened admit-list guard in lower_type's AssociativeArrayType arm.
TEST_CASE("assoc chandle/event/virtual-interface/unpacked-union keys") {
    SUBCASE("event key: distinct handles are distinct entries") {
        constexpr std::string_view src = R"(
            module m;
                int a [event];
                event e1, e2;
                initial begin
                    a[e1] = 1;
                    a[e2] = 2;
                    $display("num=%0d e1=%0d e2=%0d ex=%0d", a.num(), a[e1], a[e2], a.exists(e1));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2 e1=1 e2=2 ex=1\n");
    }
    SUBCASE("chandle key: null is a valid, distinct key") {
        constexpr std::string_view src = R"(
            import "DPI-C" function chandle mkptr();
            module m;
                int a [chandle];
                chandle c1, c2;
                initial begin
                    c1 = mkptr();
                    a[c1] = 5;
                    a[null] = 9;
                    $display("num=%0d c1v=%0d nullv=%0d exnull=%0d", a.num(), a[c1], a[null], a.exists(null));
                end
            endmodule
        )";
        const LowerResult r = lower_text(src);
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    }
    SUBCASE("virtual interface key: distinct instances are distinct entries") {
        constexpr std::string_view src = R"(
            interface bus_if; logic clk; endinterface
            module m;
                bus_if b1();
                bus_if b2();
                int a [virtual bus_if];
                virtual bus_if v1, v2;
                initial begin
                    v1 = b1; v2 = b2;
                    a[v1] = 10;
                    a[v2] = 20;
                    $display("num=%0d v1=%0d v2=%0d", a.num(), a[v1], a[v2]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2 v1=10 v2=20\n");
    }
    SUBCASE("unpacked union key: distinct member writes over the same flat storage") {
        constexpr std::string_view src = R"(
            module m;
                typedef union { byte b; shortint s; } key_t;
                int a [key_t];
                key_t k;
                initial begin
                    k.s = 16'h0102; a[k] = 1;
                    k.s = 16'h0304; a[k] = 2;
                    $display("num=%0d v1=%0d ex=%0d", a.num(), a[k], a.exists(k));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2 v1=2 ex=1\n");
    }
}

// A chandle VALUE element (LRM 6.14): a plain 64-bit POD word, admitted by the
// same guard_container_element gate a class-handle value uses (see the
// "assoc class-handle keys" test above for the KEY-side analogue). libc
// malloc/free is the no-.so probe for a non-null chandle.
TEST_CASE("assoc chandle value: absent-key null default and identity") {
    constexpr std::string_view src = R"(
        module m;
            import "DPI-C" function chandle malloc(input longint size);
            import "DPI-C" function void    free(input chandle p);
            chandle a[int];
            chandle h1, h2, x;
            initial begin
                x = a[5];
                $display("absent null=%0b", x == null);
                h1 = malloc(8);
                h2 = malloc(8);
                a[1] = h1;
                a[2] = h2;
                $display("num=%0d same=%0b other=%0b", a.num(), a[1] == h1, a[1] == a[2]);
                a.delete(1);
                $display("num=%0d exists1=%0b", a.num(), a.exists(1));
                free(h1);
                free(h2);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "absent null=1\n"
                              "num=2 same=1 other=0\n"
                              "num=1 exists1=0\n");
}

// A 4-state value element reads its power-on default X for an absent key
// (Table 7-1); a 2-state element reads 0.
TEST_CASE("assoc absent-key element default by domain") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a[int];
            bit   [7:0] b[int];
            initial begin
                a[1] = 8'hAB; b[1] = 8'hCD;
                $display("a1=%h amiss=%h", a[1], a[9]);
                $display("b1=%h bmiss=%h", b[1], b[9]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a1=ab amiss=xx\nb1=cd bmiss=00\n");
}

// Assignment is a deep copy (value semantics, LRM 7.9): mutating the copy does
// not touch the source, and vice versa.
TEST_CASE("assoc deep-copy independence") {
    constexpr std::string_view src = R"(
        module m;
            int a[int];
            int c[int];
            initial begin
                a[1] = 10; a[2] = 20;
                c = a;
                c[1] = 999;   // mutate copy
                c[3] = 30;    // add to copy
                a[2] = 888;   // mutate source
                $display("a1=%0d a2=%0d a3ex=%0d anum=%0d", a[1], a[2], a.exists(3), a.num());
                $display("c1=%0d c2=%0d c3=%0d cnum=%0d", c[1], c[2], c[3], c.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a1=10 a2=888 a3ex=0 anum=2\n"
                              "c1=999 c2=20 c3=30 cnum=3\n");
}

// An input associative-array argument is a copy-in (LRM 13.5.1 value semantics):
// the callee mutating its formal leaves the caller's array unchanged.
TEST_CASE("assoc input argument is copy-in") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int clobber(input int x[int]);
                x[1] = 777;
                x[9] = 9;
                return x.num();
            endfunction
            int a[int];
            int rc;
            initial begin
                a[1] = 1; a[2] = 2;
                rc = clobber(a);
                $display("rc=%0d a1=%0d anum=%0d a9ex=%0d", rc, a[1], a.num(), a.exists(9));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "rc=3 a1=1 anum=2 a9ex=0\n");
}

// String value element (LRM 7.8 + Table 7-1): a[k] write deep-copies the string
// into the entry; a read of an absent key returns "" (the string default) and
// does NOT create the entry (num unchanged).
TEST_CASE("assoc string value put/get, absent-read empty no create") {
    constexpr std::string_view src = R"(
        module m;
            string a[int];
            initial begin
                a[5] = "hello";
                a[2] = "world";
                $display("num=%0d a5=%s a2=%s", a.num(), a[5], a[2]);
                $display("miss=[%s] numafter=%0d", a[9], a.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=2 a5=hello a2=world\nmiss=[] numafter=2\n");
}

// Overwriting an existing key deep-copies the new string into the live entry
// (no leak, count unchanged); delete removes it.
TEST_CASE("assoc string value overwrite and delete") {
    constexpr std::string_view src = R"(
        module m;
            string a[int];
            initial begin
                a[1] = "first";
                a[1] = "second";
                $display("num=%0d a1=%s", a.num(), a[1]);
                a.delete(1);
                $display("num=%0d ex1=%0d", a.num(), a.exists(1));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=1 a1=second\nnum=0 ex1=0\n");
}

// Both key and value are strings (LRM 7.8.1 string index), ascending-key foreach.
TEST_CASE("assoc string key and string value, ascending foreach") {
    constexpr std::string_view src = R"(
        module m;
            string a[string];
            initial begin
                a["bob"] = "dog";
                a["amy"] = "cat";
                a["cal"] = "fox";
                foreach (a[k])
                    $display("k=%s v=%s", k, a[k]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "k=amy v=cat\nk=bob v=dog\nk=cal v=fox\n");
}

// Whole-array deep-copy assignment (LRM 7.8): the copy is independent, and each
// entry's string leaf is deep-copied — mutating the copy leaves the source
// untouched.
TEST_CASE("assoc string value deep-copy independence") {
    constexpr std::string_view src = R"(
        module m;
            string a[int];
            string b[int];
            initial begin
                a[1] = "x";
                a[2] = "y";
                b = a;
                b[2] = "changed";
                b[3] = "new";
                $display("a2=%s anum=%0d", a[2], a.num());
                $display("b2=%s b3=%s bnum=%0d", b[2], b[3], b.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a2=y anum=2\nb2=changed b3=new bnum=3\n");
}

// Unpacked-struct value element (LRM 7.8 + 7.2): member read/write per key, a
// member write creates the entry, an absent-key member read returns the leaf
// default (Table 7-1: 0 for a 2-state member) and does not create the entry.
TEST_CASE("assoc unpacked-struct value member access") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int a; byte b; } pair;
            pair t[int];
            initial begin
                t[1] = '{a:10, b:20};
                t[2].a = 30;
                t[2].b = 40;
                $display("num=%0d a1=%0d b1=%0d", t.num(), t[1].a, t[1].b);
                $display("a2=%0d b2=%0d", t[2].a, t[2].b);
                $display("miss_a=%0d ex9=%0d num=%0d", t[9].a, t.exists(9), t.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=2 a1=10 b1=20\na2=30 b2=40\nmiss_a=0 ex9=0 num=2\n");
}

// A 4-state struct leaf reads x on an absent key (proto x-init image), a 2-state
// leaf reads 0 -- the per-leaf power-on default the entry is created with.
TEST_CASE("assoc unpacked-struct absent-key 4-state default") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { logic [7:0] x; int y; } t_t;
            t_t t[int];
            initial begin
                t[1] = '{x:8'hab, y:5};
                $display("x1=%h y1=%0d", t[1].x, t[1].y);
                $display("xmiss=%h ymiss=%0d num=%0d", t[9].x, t[9].y, t.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "x1=ab y1=5\nxmiss=xx ymiss=0 num=1\n");
}

// Whole-struct read (s = a[k]) and write (a[k] = s) copy by value: mutating the
// copy leaves the map entry untouched.
TEST_CASE("assoc unpacked-struct whole-value read and write") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int a; byte b; } pair;
            pair t[int];
            pair s;
            initial begin
                t[1] = '{a:7, b:8};
                s = t[1];
                $display("sa=%0d sb=%0d", s.a, s.b);
                t[2] = s;
                s.a = 99;
                $display("t2a=%0d t2b=%0d sa=%0d", t[2].a, t[2].b, s.a);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "sa=7 sb=8\nt2a=7 t2b=8 sa=99\n");
}

// Whole-struct equality (LRM 11.4.5 per-member reduction) over an assoc element,
// including an absent key reading the all-default value.
TEST_CASE("assoc unpacked-struct equality") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int a; byte b; } pair;
            pair t[int];
            pair s;
            pair d;
            pair z;
            initial begin
                t[1] = '{a:5, b:6};
                s = '{a:5, b:6};
                d = '{a:5, b:7};
                z = '{a:0, b:0};
                $display("eq=%0d ne=%0d misseq=%0d num=%0d",
                         t[1] == s, t[1] == d, t[9] == z, t.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "eq=1 ne=0 misseq=1 num=1\n");
}

// Fixed unpacked-array value element: element access per key, whole-array read,
// absent-key element default.
TEST_CASE("assoc fixed-array value element") {
    constexpr std::string_view src = R"(
        module m;
            typedef int trip [0:2];
            trip t[int];
            trip r;
            initial begin
                t[1] = '{10, 20, 30};
                $display("num=%0d e0=%0d e1=%0d e2=%0d", t.num(), t[1][0], t[1][1], t[1][2]);
                r = t[1];
                $display("r0=%0d r2=%0d", r[0], r[2]);
                $display("miss=%0d num=%0d", t[5][1], t.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=1 e0=10 e1=20 e2=30\nr0=10 r2=30\nmiss=0 num=1\n");
}

// Whole-array deep-copy of an aggregate-valued assoc: the copy is independent.
TEST_CASE("assoc unpacked-struct deep-copy independence") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int a; byte b; } pair;
            pair a[int];
            pair b[int];
            initial begin
                a[1] = '{a:1, b:2};
                a[2] = '{a:3, b:4};
                b = a;
                b[2].a = 88;
                b[3] = '{a:5, b:6};
                $display("a2a=%0d anum=%0d", a[2].a, a.num());
                $display("b2a=%0d b3a=%0d bnum=%0d", b[2].a, b[3].a, b.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a2a=3 anum=2\nb2a=88 b3a=5 bnum=3\n");
}

// -- Associative array literals (LRM 7.9.11) --------------------------------

// The LRM 7.9.11 examples verbatim, and the sv-tests chapter-7 literals case: a
// `'{default: v}` initializer makes every absent key read back `v` (and no
// warning), keyed entries are created, and the default does not count as one.
TEST_CASE("assoc literal with a default (LRM 7.9.11)") {
    constexpr std::string_view src = R"(
        module m;
            string  words [int]    = '{default: "hello"};
            integer tab [string]   = '{"Peter":20, "Paul":22, "Mary":23, default:-1};
            initial begin
                $display("%s", words[1]);
                words[1] = "world";
                $display("%s %s num=%0d", words[0], words[1], words.num());
                $display("%0d %0d %0d num=%0d", tab["Peter"], tab["Mary"], tab["Nobody"],
                         tab.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "hello\n"
                              "hello world num=1\n"
                              "20 23 -1 num=3\n");
}

// A keyed literal with no default leaves absent keys at the Table 7-1 element
// default, and the entries it wrote are ordinary entries (num, foreach, first).
TEST_CASE("assoc literal without a default") {
    constexpr std::string_view src = R"(
        module m;
            int    f[int]    = '{1:10, 2:20};
            string k;
            int    g[string] = '{"b":2, "a":1};
            initial begin
                $display("f1=%0d f3=%0d num=%0d", f[1], f[3], f.num());
                if (g.first(k)) $display("first=%s", k);
                foreach (g[key]) $display("%s=%0d", key, g[key]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "f1=10 f3=0 num=2\n"
                              "first=a\n"
                              "a=1\n"
                              "b=2\n");
}

// The default is per-array state, not an entry: a.delete() keeps it (LRM 7.9.11
// makes it independent of the array's contents).
TEST_CASE("assoc literal default survives delete") {
    constexpr std::string_view src = R"(
        module m;
            int a[int] = '{default: 7};
            initial begin
                a[1] = 1;
                a.delete();
                $display("miss=%0d num=%0d", a[9], a.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "miss=7 num=0\n");
}

// "The nonexistent element shall be allocated with its default or user-specified initial value
// before any reference to that element" (LRM 7.8.7), whose example is the first line.
TEST_CASE("assoc literal default is the initial value of a new entry") {
    CHECK(run_capture(R"(
module top;
  typedef struct { int i; string s; } k_t;
  int a[int] = '{default: 1}; logic [7:0] d[int] = '{default: 8'hAA}, e[int];
  string w[int] = '{default: "hello"}; int m[k_t]; k_t k = '{1, "k"};
  mailbox #(int) mb = new; int n;
  function automatic void add(ref int x); x += 10; endfunction
  function automatic logic [7:0] loc(); logic [7:0] t[int] = '{default: 8'hF0}; t[1][0] = 1; return t[1]; endfunction
  initial begin
    a[1]++;                              $display("incr %0d %0d", a[1], a.num());
    d[5][0] = 1;                         $display("bit %h %h %0d", d[5], d[6], d.num());
    add(a[2]);                           $display("ref %0d %0d", a[2], a.num());
    w[1].putc(0, "j"); w[2][0] = "b";    $display("string %s %s %s", w[1], w[2], w[3]);
    m = '{default: -1}; m[k][0] = 0;     $display("struct key %0d %0d", m[k], m.num());
    n = mb.try_get(a[3]);                $display("mailbox %0d %0d %0d", n, a[3], a.num());
    d.delete(); d[7][0] = 1;             $display("delete %h", d[7]);
    e = d; e[8][2] = 1;                  $display("copy %h", e[8]);
    d = '{1: 8'h01}; d[2][0] = 1;        $display("cleared %h", d[2]);
    $display("local %h", loc());
  end
endmodule
)") == "incr 2 1\nbit ab aa 1\nref 11 2\nstring jello bello hello\nstruct key -2 1\n"
       "mailbox 0 1 3\ndelete ab\ncopy ae\ncleared xX\nlocal f1\n");
}

// Each new entry has a new event (LRM Table 6-7), also after a read of an absent key has made
// the one that such reads share.
TEST_CASE("assoc entry: a read of an absent event does not give later entries the same event") {
    CHECK(run_capture(R"(
module top;
  typedef struct { int n; event ev; } st_t;
  st_t s[int], t[int];
  event x;
  initial begin
    x = s[9].ev; s[1].n = 1; s[2].n = 1;
    $display("%0d %0d", s[1].ev == s[2].ev, s[1].ev == x);
    t = s; t[3].n = 1; t[4].n = 1;
    $display("%0d %0d %0d", t[3].ev == t[4].ev, t[3].ev == x, t.num());
  end
endmodule
)") == "0 0\n0 0 4\n");
}

// The default is part of the value, so a whole-array copy carries it and a copy
// from an array without one clears the target's.
TEST_CASE("assoc literal default follows a whole-array copy") {
    constexpr std::string_view src = R"(
        module m;
            int a[int] = '{default: 7};
            int b[int];
            int c[int];
            initial begin
                b = a;
                $display("bmiss=%0d bexists=%0d", b[9], b.exists(9));
                c[3] = 3;
                a = c;
                $display("amiss=%0d anum=%0d", a[9], a.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "bmiss=7 bexists=0\n"
                              "amiss=0 anum=1\n");
}

// A literal is also an assignment RHS, and it replaces the whole array: the old
// entries and the old default both go. Works on a procedural local and inside a
// function, where the array is frame storage.
TEST_CASE("assoc literal as an assignment and in a subroutine") {
    constexpr std::string_view src = R"(
        module m;
            int g[int] = '{default: 1};
            function automatic int pick(int k);
                int t[int] = '{5:50, default:8};
                return t[k];
            endfunction
            initial begin
                g[7] = 70;
                g = '{2:20, default:42};
                $display("g2=%0d g7=%0d num=%0d", g[2], g[7], g.num());
                g = '{3:30};
                $display("g3=%0d gmiss=%0d num=%0d", g[3], g[9], g.num());
                $display("fn=%0d %0d", pick(5), pick(6));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "g2=20 g7=42 num=1\n"
                              "g3=30 gmiss=0 num=1\n"
                              "fn=50 8\n");
}

// A wildcard-index array takes a default too (7.9.11 puts no restriction on the
// index type; only the index LOCATOR methods exclude `[*]`), and a real value
// element folds the same way.
TEST_CASE("assoc literal over a wildcard index and a real element") {
    constexpr std::string_view src = R"(
        module m;
            int  w[*]   = '{default: 5};
            real r[int] = '{1:1.5, default:2.5};
            initial begin
                $display("w=%0d num=%0d", w[3], w.num());
                $display("r1=%0.2f rmiss=%0.2f", r[1], r[9]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "w=5 num=0\n"
                              "r1=1.50 rmiss=2.50\n");
}

// -- Selects THROUGH an associative entry (LRM 7.8 x 7.10 / 7.5) --
//
// LRM 7.8.6: a READ creates nothing. 7.8.7: a WRITE creates the entry, after which the fresh
// empty container drops the element write (7.10).
//
// No oracle: iverilog compiles neither a nested associative array nor a `foreach`
// over one.
TEST_CASE("element select through an associative entry that is a queue") {
    constexpr std::string_view src = R"(
        module m;
            int all[string][$];
            initial begin
                all["k"].push_back(5);
                all["k"].push_back(6);
                $display("read %0d %0d size=%0d", all["k"][0], all["k"][1], all["k"].size());
                all["k"][1] = 9;
                $display("wrote %0d num=%0d", all["k"][1], all.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "read 5 6 size=2\nwrote 9 num=1\n");
}

TEST_CASE("element select through an associative entry that is a dynamic array") {
    constexpr std::string_view src = R"(
        module m;
            int all[string][];
            initial begin
                all["k"] = new[3];
                all["k"][2] = 8;
                $display("%0d %0d num=%0d", all["k"][0], all["k"][2], all.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 8 num=1\n");
}

// The 7.8.6 half, stated as an assertion rather than a comment: a read of an absent
// key yields the element default and leaves num / exists alone. Checked at all three
// nesting shapes, because each resolves the entry through a different path — the
// container-element ring math, the inner map's handle, and a struct member's GEP.
TEST_CASE("a nested read never creates the entry") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int f[$]; } S;
            int aq[string][$];
            int aa[string][string];
            S   as[string];
            initial begin
                aq["k"].push_back(1);
                aa["a"]["b"] = 2;
                as["k"].f.push_back(3);
                $display("%0d %0d %0d", aq["miss"][0], aa["miss"]["x"], as["miss"].f[0]);
                $display("num %0d %0d %0d", aq.num(), aa.num(), as.num());
                $display("exists %0d %0d %0d", aq.exists("miss"), aa.exists("miss"), as.exists("miss"));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 0 0\nnum 1 1 1\nexists 0 0 0\n");
}

// The 7.8 half: writing through an absent key creates the entry, and the element
// write then falls off the end of the fresh empty container (7.10) rather than
// growing it.
TEST_CASE("a nested write creates the entry and drops the out-of-range element") {
    constexpr std::string_view src = R"(
        module m;
            int all[string][$];
            initial begin
                all["new"][0] = 7;
                $display("num=%0d size=%0d", all.num(), all["new"].size());
                all["new"].push_back(1);
                all["new"][0] = 7;
                $display("num=%0d size=%0d v=%0d", all.num(), all["new"].size(), all["new"][0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "num=1 size=0\nnum=1 size=1 v=7\n");
}

// Three levels, and a mutating method on a nested receiver: `all[a][b].push_back(v)`
// must create BOTH entries (the receiver of a mutating method is a variable, 7.10),
// while the read leaves the map alone.
TEST_CASE("three levels of nesting, and a mutating method through two entries") {
    constexpr std::string_view src = R"(
        module m;
            int all[string][string][$];
            initial begin
                all["a"]["b"].push_back(4);
                $display("v=%0d num=%0d inner=%0d", all["a"]["b"][0], all.num(), all["a"].num());
                $display("absent=%0d num=%0d", all["x"]["y"][0], all.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "v=4 num=1 inner=1\nabsent=0 num=1\n");
}

// A `ref` bound THROUGH an entry aliases the element live, and both nesting levels
// are watched: the map's own epoch (a delete frees the entry) and the entry's
// container epoch (a push moves the element). The witnesses are checked
// outermost-first, which is what makes the inner one safe to read at all — it lives
// inside the map's payload. See docs/design/data-model.md.
TEST_CASE("ref through an associative entry sees writes and detects both levels") {
    CHECK(run_capture(R"(
        module m;
            int all[string][$];
            task automatic bump(ref int x);
                #5 x = x + 100;
            endtask
            initial begin
                all["k"].push_back(7);
                bump(all["k"][0]);
                $display("v=%0d num=%0d", all["k"][0], all.num());
            end
        endmodule
    )") == "v=107 num=1\n");
}

// `%p` of an associative array (LRM 21.2.1.6). The flat runtime container formatter
// addresses an element as `base + i*stride`, which a keyed table cannot answer, so
// this renders through the same frontend IR loop a queue with a non-flat element
// already uses -- keyed by rt_assoc_first / next instead of by an index
// (lower/SystemTasks.cpp's build_assoc_p_string). Ordering is asserted only for integral and
// string keys; LRM 7.8.5 leaves it implementation-defined otherwise
// (docs/design/containers.md).
TEST_CASE("%p of an associative array renders '{key:value} in key order") {
    SUBCASE("integral key, integral value, as a direct operand") {
        const std::string out = run_capture(R"(
            module t;
              int a[int];
              initial begin
                $display("%p", a);
                a[3] = 30; a[1] = 10; a[2] = 20;
                $display("%p", a);
              end
            endmodule
        )");
        CHECK(out == "'{}\n'{1:10, 2:20, 3:30}\n");
    }
    SUBCASE("string key, string value") {
        const std::string out = run_capture(R"(
            module t;
              string a[string];
              initial begin
                a["b"] = "two"; a["a"] = "one";
                $display("%p", a);
              end
            endmodule
        )");
        CHECK(out == "'{\"a\":\"one\", \"b\":\"two\"}\n");
    }
    SUBCASE("aggregate and container values recurse like any other leaf") {
        const std::string out = run_capture(R"(
            module t;
              typedef struct { int a; string s; } pair_t;
              pair_t p[int];
              int    q[int][$];
              initial begin
                p[1] = '{7, "hi"};
                p[2] = '{8, "yo"};
                q[5].push_back(1);
                q[5].push_back(2);
                $display("%p", p);
                $display("%p", q);
              end
            endmodule
        )");
        CHECK(out == "'{1:'{a:7, s:\"hi\"}, 2:'{a:8, s:\"yo\"}}\n'{5:'{1, 2}}\n");
    }
    SUBCASE("as a leaf of an unpacked struct, and over a wildcard index") {
        const std::string out = run_capture(R"(
            module t;
              typedef struct { int n; int m[int]; } holder_t;
              holder_t h;
              int      w[*];
              initial begin
                h.n = 4;
                h.m[9] = 90;
                w[7] = 70;
                $display("%p", h);
                $display("%p", w);
              end
            endmodule
        )");
        CHECK(out == "'{n:4, m:'{9:90}}\n'{7:70}\n");
    }
}

// Array query functions (LRM 20.7) on an associative array are legal only
// for an INTEGRAL index type ("Use on associative array dimensions is
// restricted to index types with integral values"); $left = 0, $right = the
// index type's maximum representable bit pattern (for a SIGNED key type
// this reads back as -1, not the largest positive value -- slang's own
// RightFunction::eval builds an all-ones SVInt regardless of sign, and the
// const-fold path for a compile-time-constant assoc array would answer the
// same value), $increment = -1: all three unconditional per the clause.
// $low / $high are the lowest / highest currently ALLOCATED key (not
// $right's type maximum), 'x if the map is empty -- for a 2-state key type
// (`int` here) 'x degrades to 0, since a 2-state value cannot hold X (see
// the 4-state case below). Neither iverilog nor verilator is an oracle for associative
// arrays (see the file header): pinned directly against LRM 20.7 and
// slang's reference eval (QueryFuncs.cpp), which Clotho's own const-fold
// path above already reuses for anything that folds.
TEST_CASE("array query functions (LRM 20.7): integral-keyed associative array runtime path") {
    constexpr std::string_view src = R"(
        module t;
            int m[int];
            initial begin
                m[5] = 1; m[2] = 2; m[100] = 3;
                $display("m: size=%0d left=%0d right=%0d low=%0d high=%0d inc=%0d dims=%0d",
                         $size(m), $left(m), $right(m), $low(m), $high(m), $increment(m), $dimensions(m));
                m.delete();
                $display("m-empty: size=%0d low=%0d high=%0d", $size(m), $low(m), $high(m));
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "m: size=3 left=0 right=-1 low=2 high=100 inc=-1 dims=2\n"
          "m-empty: size=0 low=0 high=0\n");
}

TEST_CASE("array query functions (LRM 20.7): a 4-state associative key's empty $low/$high is 'x") {
    constexpr std::string_view src = R"(
        module t;
            integer m[integer];
            initial begin
                $display("empty low=%0d high=%0d", $low(m), $high(m));
                m[7] = 1; m[3] = 2;
                $display("filled low=%0d high=%0d", $low(m), $high(m));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "empty low=x high=x\nfilled low=3 high=7\n");
}

// The clause's shared ArrayQueryFunction result type is the index type
// itself (slang: "If the index is known, the result type is the index
// type"), not a fixed 32-bit `integer` -- so $right / $increment's 32-bit
// formula (all-ones / -1) truncates to the key's own width: an unsigned
// 4-bit key's $right is 4'hF = 15, and -1's bit pattern read as unsigned
// 4-bit is also 15.
TEST_CASE("array query functions (LRM 20.7): an unsigned key's $right/$increment truncate to the index type") {
    constexpr std::string_view src = R"(
        module t;
            bit [3:0] u[bit [3:0]];
            initial begin
                u[4'd5] = 4'd1; u[4'd2] = 4'd2;
                $display("u: size=%0d left=%0d right=%0d low=%0d high=%0d inc=%0d",
                         $size(u), $left(u), $right(u), $low(u), $high(u), $increment(u));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "u: size=2 left=0 right=15 low=2 high=5 inc=15\n");
}

// LRM 20.7: "Use on associative array dimensions is restricted to index
// types with integral values" -- a string-keyed (non-integral) assoc array
// is refused at semantic-check time (slang's QueryOnAssociativeWildcard),
// before Clotho ever lowers the call.
TEST_CASE("array query functions (LRM 20.7): a non-integral associative key is refused") {
    const LowerResult r = lower_text(R"(
        module t;
            int m[string];
            initial begin
                m["a"] = 1;
                $display("%0d", $left(m));
            end
        endmodule
    )");
    clotho::test::check_error(r, ErrorReason::Illegal, "non-integral");
}

// P4a: whole-associative-array equality (LRM
// 11.4.5 / 7.9) used to be silently wrong -- is_assoc was absent from the
// aggregate-equality dispatch, so `a == b` fell through to the scalar plane
// path and compared handle words instead of contents. Two maps are equal iff
// they hold the same set of entries.
TEST_CASE("assoc whole-array equality (P4a)") {
    SUBCASE("integral value: equal, then a value differs, then sizes differ") {
        constexpr std::string_view src = R"(
            module m;
                int a[int];
                int b[int];
                initial begin
                    a[1] = 5; a[2] = 6;
                    b[1] = 5; b[2] = 6;
                    $display("eq=%0d ne=%0d", a == b, a != b);
                    b[2] = 999;
                    $display("eq2=%0d ne2=%0d", a == b, a != b);
                    b[2] = 6; b[3] = 7;
                    $display("eq3=%0d ne3=%0d", a == b, a != b);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "eq=1 ne=0\n"
                                  "eq2=0 ne2=1\n"
                                  "eq3=0 ne3=1\n");
    }
    SUBCASE("as many entries under other keys, struct keys and nested arrays") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { int i; string s; } key_t;
                int a[key_t][int], b[key_t][int];
                initial begin
                    a['{1, "p"}][7] = 1; a['{2, "q"}][8] = 2;
                    b['{2, "q"}][8] = 2; b['{1, "p"}][7] = 1;
                    $display("%0d", a == b);
                    b['{1, "p"}][7] = 3;
                    $display("%0d", a == b);
                    b['{1, "p"}].delete(7); b['{1, "p"}][6] = 1;
                    $display("%0d", a == b);
                    b = a; b.delete('{1, "p"}); b['{1, "r"}][7] = 1;
                    $display("%0d %0d", a == b, a !== b);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "1\n0\n0\n0 1\n");
    }
    SUBCASE("string keys, case equality, empty maps") {
        constexpr std::string_view src = R"(
            module m;
                int a[string];
                int b[string];
                int c[string];
                initial begin
                    a["x"] = 1; a["y"] = 2;
                    b["x"] = 1; b["y"] = 2;
                    c["x"] = 1;
                    $display("eq=%0d ne=%0d ceq=%0d cne=%0d", a == b, a != b, a === b, a !== b);
                    $display("eqc=%0d nec=%0d", a == c, a != c);
                    b.delete();
                    $display("eqempty=%0d", a == b);
                    a.delete();
                    $display("botempty=%0d", a == b);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "eq=1 ne=0 ceq=1 cne=0\n"
                                  "eqc=0 nec=1\n"
                                  "eqempty=0\n"
                                  "botempty=1\n");
    }
    // Case equality (===) compares x/z as values, so it works for a 4-state
    // value element.
    SUBCASE("case equality with a 4-state value element, including x/z") {
        constexpr std::string_view src = R"(
            module m;
                logic [3:0] a[int];
                logic [3:0] b[int];
                initial begin
                    a[1] = 4'b0101;
                    b[1] = 4'b0101;
                    $display("ceq=%0d", a === b);
                    b[1] = 4'bxxxx;
                    $display("ceq2=%0d cne2=%0d", a === b, a !== b);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "ceq=1\nceq2=0 cne2=1\n");
    }
    // A queue of 4-state values as the KEY itself: the alloca-backed
    // unknown-bit accumulator (fixing a latent SSA-dominance bug across the
    // P2 container-key runtime loop) must not crash the JIT verifier.
    SUBCASE("queue-of-4-state key regression: no SSA dominance crash") {
        constexpr std::string_view src = R"(
            module m;
                typedef logic [3:0] q4_t[$];
                int a[q4_t];
                q4_t k;
                initial begin
                    k = '{4'b0101, 4'b1010}; a[k] = 1;
                    k = '{4'b0101, 4'b1111}; a[k] = 2;
                    $display("num=%0d", a.num());
                    k = '{4'b0101, 4'b1010};
                    $display("get=%0d", a[k]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nget=1\n");
    }
    // Logical equality with a 4-state-capable value element is refused until the
    // key-set-mismatch x rule is settled.
    SUBCASE("logical equality with a 4-state value element is refused") {
        const LowerResult r = lower_text(R"(
            module m;
                logic [3:0] a[int];
                logic [3:0] b[int];
                initial $display("%0d", a == b);
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("4-state-capable value element") != std::string::npos);
    }
}

// P4c: a whole-array `'{key: value, ...}` literal
// pattern used lower_expr for the key, bypassing lower_assoc_key -- wrong for
// any key needing a PLACE rather than a plane value (an aggregate key, or a
// bare queue / dynamic-array / associative-array key). Unreachable before
// P1-P3 widened the admitted key kinds (only integral / string / class-handle
// keys existed, all plane values); routed through lower_assoc_key now.
TEST_CASE("assoc literal pattern with a non-scalar key (P4c)") {
    SUBCASE("struct key, including default and overwrite via a second literal") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { byte b; int i; } k_t;
                int a [k_t];
                k_t k;
                initial begin
                    a = '{ '{8'd1, 10} : 100, '{8'd2, 20} : 200, default: -1 };
                    $display("num=%0d", a.num());
                    k = '{8'd1, 10}; $display("v1=%0d", a[k]);
                    k = '{8'd2, 20}; $display("v2=%0d", a[k]);
                    k = '{8'd9, 90}; $display("vdef=%0d", a[k]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\n"
                                  "v1=100\n"
                                  "v2=200\n"
                                  "vdef=-1\n");
    }
    SUBCASE("bare queue key") {
        constexpr std::string_view src = R"(
            module m;
                typedef int q_t[$];
                int a [q_t];
                q_t q;
                initial begin
                    a = '{ '{1, 2, 3} : 10, '{4, 5} : 20 };
                    $display("num=%0d", a.num());
                    q = '{1, 2, 3}; $display("v1=%0d", a[q]);
                    q = '{4, 5};    $display("v2=%0d", a[q]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "num=2\nv1=10\nv2=20\n");
    }
}

// P4d: `%p` of an assoc renders each key by the
// ordinary %p leaf rules (LRM 21.2.1.6), in sorted-key order. An unpacked
// struct / fixed-array key has no plane value, and the pre-existing code
// unconditionally tried to Load-and-format it through the SCALAR leaf path
// (which assumes a packed value and crashed -- a slang assertion casting the
// key's unpacked struct type as packed) instead of the aggregate lvalue path
// `a[k]` itself already splits on (key_operand()). Fixed to make that same
// split; a bare queue / dynamic-array / associative-array key (P2/P3) still
// refuses %p cleanly, matching the pre-existing "container VALUE element"
// limitation (expand_p_scalar's is_handle_ref guard) rather than crashing.
TEST_CASE("assoc %p rendering (P4d)") {
    SUBCASE("struct key: renders without crashing, in sorted-key order") {
        constexpr std::string_view src = R"(
            module m;
                typedef struct { byte b; int i; } k_t;
                int a [k_t];
                initial begin
                    a['{8'd3, 30}] = 3;
                    a['{8'd1, 10}] = 1;
                    a['{8'd2, 20}] = 2;
                    $display("%p", a);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "'{'{b:1, i:10}:1, '{b:2, i:20}:2, '{b:3, i:30}:3}\n");
    }
    SUBCASE("fixed-array key, class-handle key, and a nested-assoc struct member") {
        constexpr std::string_view src = R"(
            module m;
                typedef byte arr_t [0:1];
                int c [arr_t];
                arr_t ak;
                class C; int x; endclass
                int d [C];
                C obj;
                typedef int im_t [int];
                typedef struct { byte b; im_t m; } k2_t;
                int e [k2_t];
                k2_t k2;
                initial begin
                    ak[0] = 1; ak[1] = 2; c[ak] = 3;
                    $display("%p", c);
                    obj = new; d[obj] = 4;
                    $display("%p", d);
                    k2.b = 1; k2.m.delete(); k2.m[10] = 20; e[k2] = 5;
                    $display("%p", e);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "'{'{1, 2}:3}\n"
                                  "'{C:4}\n"
                                  "'{'{b:1, m:'{10:20}}:5}\n");
    }
    SUBCASE("a bare queue key refuses %p cleanly (no crash)") {
        const LowerResult r = lower_text(R"(
            module m;
                typedef int q_t[$];
                int a [q_t];
                initial begin
                    a['{1, 2, 3}] = 5;
                    $display("%p", a);
                end
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("container or aggregate element") != std::string::npos);
    }
}

// 7.9.6 / 7.9.7 define `next` / `prev` for an index argument and say nothing of one with an x or z
// bit; Clotho reads it as an invalid index (7.8.4, 7.8.6): the call finds no entry, returns 0, leaves the
// argument alone and warns under --sanitize=bounds as any invalid index does (docs/LRM_NOTES.md note 74).
// `first` and `last` do not read their argument. It used to be taken as 0 (next(x) found the entry
// after 0). iverilog 13 cannot parse an associative array: derived from the clauses.
TEST_CASE("assoc next/prev with an x or z index argument finds nothing and warns") {
    constexpr std::string_view src = R"(
        module m;
            int     an [integer];
            integer ix;
            int     rc;
            initial begin
                an[-5] = 1; an[0] = 2; an[4] = 3;
                ix = 'x; rc = an.next(ix); $display("next rc=%0d x=%b", rc, ix === 'x);
                ix = 'z; rc = an.prev(ix); $display("prev rc=%0d z=%b", rc, ix === 'z);
                ix = 0;  rc = an.next(ix); $display("ok rc=%0d ix=%0d", rc, ix);
                ix = 'x; rc = an.first(ix); $display("first rc=%0d ix=%0d", rc, ix);
                ix = 'x; rc = an.last(ix);  $display("last rc=%0d ix=%0d", rc, ix);
            end
        endmodule
    )";
    std::string          err;
    ir::SimulationConfig config;
    config.sanitizers = static_cast<uint32_t>(ir::Sanitizer::Bounds);
    CHECK(run_capture_err(src, config, err) == "next rc=0 x=1\n"
                                               "prev rc=0 z=1\n"
                                               "ok rc=1 ix=4\n"
                                               "first rc=1 ix=-5\n"
                                               "last rc=1 ix=4\n");
    CHECK(count_substr(err, "warning: associative array key is invalid (x or z)") == 2);
}

// A write through an entry of an associative array allocates every entry on the way to it, however
// the write is spelled (LRM 7.8.7), and an input actual allocates none (7.8.6). The designs and the
// expected output are an independent author's, derived from the LRM alone.
TEST_CASE("assoc nested entry: a write of any form allocates the outer entry") {
    SUBCASE("whole values") {
        constexpr std::string_view src = R"(
module top;
  typedef struct { int x; int y; } xy_t;
  class C; int v; function new(int a); v = a; endfunction endclass
  int    mi [int][int];
  string ms [string][string];
  C      mc [int][int];
  xy_t   mx [int][int];
  int    m3 [int][int][int];
  logic [3:0] ml [int][int];
  xy_t s;
  C c;
  initial begin
    mi[1][2] = 7;
    $display("int   o=%0d i=%0d v=%0d", mi.num(), mi[1].num(), mi[1][2]);
    mi[1][3] = 8;
    $display("int2  o=%0d i=%0d v=%0d", mi.num(), mi[1].num(), mi[1][3]);
    mi[5][6] = 9;
    $display("int3  o=%0d i1=%0d i5=%0d v=%0d", mi.num(), mi[1].num(), mi[5].num(), mi[5][6]);
    ms["a"]["b"] = "hi";
    ms["a"]["c"] = "yo";
    $display("str   o=%0d i=%0d v=%s/%s", ms.num(), ms["a"].num(), ms["a"]["b"], ms["a"]["c"]);
    c = new(5);
    mc[1][2] = c;
    mc[3][4] = null;
    $display("cls   o=%0d i1=%0d i3=%0d v=%0d same=%0d null=%0d", mc.num(), mc[1].num(), mc[3].num(), mc[1][2].v, mc[1][2] == c, mc[3][4] == null);
    s.x = 10; s.y = 20;
    mx[1][2] = s;
    mx[3][4] = '{x: 30, y: 40};
    $display("strct o=%0d i=%0d v=%0d,%0d %0d,%0d", mx.num(), mx[1].num(), mx[1][2].x, mx[1][2].y, mx[3][4].x, mx[3][4].y);
    m3[1][2][3] = 4;
    $display("lvl3  o=%0d m=%0d i=%0d v=%0d", m3.num(), m3[1].num(), m3[1][2].num(), m3[1][2][3]);
    ml[1][2] = 4'b10xz;
    $display("4st   o=%0d i=%0d v=%b", ml.num(), ml[1].num(), ml[1][2]);
    $display("exists %0d %0d %0d %0d", mi.exists(1), mi[1].exists(2), mi[1].exists(4), mi.exists(2));
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(int   o=1 i=1 v=7
int2  o=1 i=2 v=8
int3  o=2 i1=2 i5=1 v=9
str   o=1 i=2 v=hi/yo
cls   o=2 i1=1 i3=1 v=5 same=1 null=1
strct o=2 i=1 v=10,20 30,40
lvl3  o=1 m=1 i=1 v=4
4st   o=1 i=1 v=10xz
exists 1 1 0 0
)");
    }
    SUBCASE("containers and their methods") {
        constexpr std::string_view src = R"(
module top;
  typedef struct { int n; int q[$]; } sq_t;
  int    mq [int][$];
  int    md [int][];
  int    ma [int][string];
  int    mm [int][int][$];
  sq_t   ms [int][int];
  initial begin
    mq[1] = {5, 6, 7};
    $display("queue  o=%0d size=%0d last=%0d", mq.num(), mq[1].size(), mq[1][2]);
    mq[2].push_back(9);
    mq[3].push_front(4);
    $display("pushq  o=%0d s2=%0d v2=%0d s3=%0d v3=%0d", mq.num(), mq[2].size(), mq[2][0], mq[3].size(), mq[3][0]);
    md[1] = new[3];
    md[2] = '{4, 5};
    $display("dyn    o=%0d s1=%0d s2=%0d v=%0d", md.num(), md[1].size(), md[2].size(), md[2][1]);
    ma[1] = '{"a": 1, "b": 2};
    ma[2] = ma[1];
    $display("assoc  o=%0d i1=%0d i2=%0d a=%0d", ma.num(), ma[1].num(), ma[2].num(), ma[2]["a"]);
    mm[1][2].push_back(3);
    $display("lvl3q  o=%0d m=%0d size=%0d v=%0d", mm.num(), mm[1].num(), mm[1][2].size(), mm[1][2][0]);
    ms[1][2].q.push_back(8);
    $display("stq    o=%0d i=%0d n=%0d size=%0d v=%0d", ms.num(), ms[1].num(), ms[1][2].n, ms[1][2].q.size(), ms[1][2].q[0]);
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(queue  o=1 size=3 last=7
pushq  o=3 s2=1 v2=9 s3=1 v3=4
dyn    o=2 s1=3 s2=2 v=5
assoc  o=2 i1=2 i2=2 a=1
lvl3q  o=1 m=1 size=1 v=3
stq    o=1 i=1 n=0 size=1 v=8
)");
    }
    SUBCASE("bits, compound assignment and increment") {
        constexpr std::string_view src = R"(
module top;
  bit [7:0] mb [int][int];
  int       mi [int][int];
  int       k = 2;
  initial begin
    mb[1][2][3] = 1;
    $display("bitsel o=%0d i=%0d v=%0d", mb.num(), mb[1].num(), mb[1][2]);
    mb[3][4][7:4] = 4'hF;
    $display("partsel o=%0d i=%0d v=%0d", mb.num(), mb[3].num(), mb[3][4]);
    mb[5][6][k +: 3] = 3'b101;
    $display("idxsel o=%0d i=%0d v=%0d", mb.num(), mb[5].num(), mb[5][6]);
    mb[7][7][k -: 2] = 2'b11;
    $display("idxsel2 o=%0d i=%0d v=%0d", mb.num(), mb[7].num(), mb[7][7]);
    mi[1][2] += 5;
    mi[1][3] -= 3;
    mi[2][1] |= 6;
    $display("comp   o=%0d i1=%0d i2=%0d v=%0d,%0d,%0d", mi.num(), mi[1].num(), mi[2].num(), mi[1][2], mi[1][3], mi[2][1]);
    mi[3][1]++;
    --mi[3][2];
    mi[4][5]--;
    $display("incdec o=%0d i3=%0d i4=%0d v=%0d,%0d,%0d", mi.num(), mi[3].num(), mi[4].num(), mi[3][1], mi[3][2], mi[4][5]);
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(bitsel o=1 i=1 v=8
partsel o=2 i=1 v=240
idxsel o=3 i=1 v=20
idxsel2 o=4 i=1 v=6
comp   o=2 i1=2 i2=1 v=5,-3,6
incdec o=4 i3=2 i4=1 v=1,-1,-1
)");
    }
    SUBCASE("a member of a struct") {
        constexpr std::string_view src = R"(
module top;
  typedef struct { int x; int q[$]; } s_t;
  s_t one[int];
  s_t two[int][int];
  s_t m[int][int];
  s_t three[int][int][int];
  function automatic void f_ref(ref int r); r = 7; endfunction
  function automatic void f_out(output int o); o = 8; endfunction
  initial begin
    one[1].x = 5;
    two[1][2].x = 5;
    two[3][4].q.push_back(7);
    $display("one: num=%0d x=%0d", one.num(), one[1].x);
    $display("two: num=%0d x=%0d size=%0d", two.num(), two[1][2].x, two[3][4].q.size());
    m[1][1].x += 6;
    f_ref(m[2][2].x);
    f_out(m[3][3].x);
    m[4][4].x++;
    three[1][2][3].x = 9;
    $display("member: num=%0d x=%0d,%0d,%0d,%0d", m.num(), m[1][1].x, m[2][2].x, m[3][3].x, m[4][4].x);
    $display("three: num=%0d,%0d x=%0d", three.num(), three[1].num(), three[1][2][3].x);
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(one: num=1 x=5
two: num=2 x=5 size=1
member: num=4 x=6,7,8,1
three: num=1,1 x=9
)");
    }
    SUBCASE("subroutine actuals and concatenations") {
        constexpr std::string_view src = R"(
module top;
  int m [int][int];
  bit [3:0] mc [int][int];
  bit [3:0] x;
  int rv;
  task automatic t_out(output int o);
    $display("in_out   m.num=%0d", m.num());
    o = 11;
  endtask
  task automatic t_inout(inout int io);
    $display("in_inout m.num=%0d io=%0d", m.num(), io);
    io = io + 5;
  endtask
  task automatic t_ref(ref int r);
    $display("in_ref   m.num=%0d r=%0d", m.num(), r);
    r = 21;
  endtask
  task automatic t_nop(ref int r); endtask
  function automatic int f_out(output int o); o = 31; return 1; endfunction
  function automatic int f_in(int a); return a; endfunction
  initial begin
    t_out(m[1][2]);
    $display("out    o=%0d i=%0d v=%0d", m.num(), m[1].num(), m[1][2]);
    t_inout(m[2][3]);
    $display("inout  o=%0d i=%0d v=%0d", m.num(), m[2].num(), m[2][3]);
    t_ref(m[3][4]);
    $display("ref    o=%0d i=%0d v=%0d", m.num(), m[3].num(), m[3][4]);
    t_nop(m[4][5]);
    $display("nop    o=%0d i=%0d v=%0d", m.num(), m[4].num(), m[4][5]);
    rv = f_out(m[5][6]);
    $display("fout   rv=%0d o=%0d i=%0d v=%0d", rv, m.num(), m[5].num(), m[5][6]);
    rv = f_in(m[7][8]);
    $display("fin    rv=%0d o=%0d e=%0d", rv, m.num(), m.exists(7));
    {mc[1][2], x} = 8'hA5;
    $display("concat o=%0d i=%0d v=%h x=%h", mc.num(), mc[1].num(), mc[1][2], x);
    {mc[2][3], mc[3][4]} = 8'h3C;
    $display("concat2 o=%0d i=%0d,%0d v=%h,%h", mc.num(), mc[2].num(), mc[3].num(), mc[2][3], mc[3][4]);
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(in_out   m.num=0
out    o=1 i=1 v=11
in_inout m.num=1 io=0
inout  o=2 i=1 v=5
in_ref   m.num=3 r=0
ref    o=3 i=1 v=21
nop    o=4 i=1 v=0
fout   rv=1 o=5 i=1 v=31
fin    rv=0 o=5 e=0
concat o=1 i=1 v=a x=5
concat2 o=3 i=1,1 v=3,c
)");
    }
}

// The argument of first / last / next / prev is a `ref` (LRM 7.9.4-7.9.7), so it can be an
// entry of another associative array.
TEST_CASE("assoc traversal writes its key to an associative-array entry") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { string s; int i; } key_t;
            int    aa[int], by_str[string], by_key[key_t];
            int    plain, bb[int], nn[int][int];
            string ks[int];
            key_t  kk[int];
            initial begin
                aa[10] = 0; aa[20] = 0; aa[30] = 0;
                void'(aa.last(plain));    $display("plain %0d", plain);
                bb[5] = 10;
                void'(aa.next(bb[5]));    $display("next %0d num %0d", bb[5], bb.num());
                void'(aa.prev(bb[5]));    $display("prev %0d num %0d", bb[5], bb.num());
                void'(aa.first(bb[6]));   $display("first %0d num %0d", bb[6], bb.num());
                void'(aa.last(nn[1][2])); $display("last %0d num %0d %0d", nn[1][2], nn.num(), nn[1].num());
                by_str["a"] = 0;
                void'(by_str.first(ks[1])); $display("string %s", ks[1]);
                by_key['{"m", 4}] = 0;
                void'(by_key.first(kk[1])); $display("struct %s %0d", kk[1].s, kk[1].i);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "plain 30\n"
                              "next 20 num 1\n"
                              "prev 10 num 1\n"
                              "first 10 num 2\n"
                              "last 30 num 1 1\n"
                              "string a\n"
                              "struct m 4\n");
}

// LRM 7.8.7: an entry is allocated when it is an "actual to an argument passed by
// reference", before the call and whether or not the call finds a key. 7.9.6: with no key
// to find "the index is unchanged".
TEST_CASE("assoc traversal allocates the entry its key argument names") {
    constexpr std::string_view src = R"(
        module m;
            int empty[int], bb[int], dd[int] = '{default: 7}, self[int];
            int k = 3, r;
            initial begin
                r = empty.first(bb[5]); $display("%0d %0d %0d", r, bb.num(), bb[5]);
                r = empty.next(dd[5]);  $display("%0d %0d %0d", r, dd.num(), dd[5]);
                r = empty.last(k);      $display("%0d %0d", r, k);
                self[9] = 1;
                r = self.first(self[4]); $display("%0d %0d %0d", r, self.num(), self[4]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 1 0\n0 1 7\n0 3\n1 2 4\n");
}

// The argument is one variable, so what selects it is evaluated once.
TEST_CASE("assoc traversal evaluates what selects its key argument once") {
    constexpr std::string_view src = R"(
        module m;
            int aa[int], q[$], bb[int], i, r;
            initial begin
                aa[10] = 0; aa[20] = 0;
                q = '{10, 10, 10};
                r = aa.next(q[i++]);  $display("%0d %0d %0d %0d", r, i, q[0], q[1]);
                r = aa.first(bb[i++]); $display("%0d %0d %0d %0d", r, i, bb.num(), bb[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 20 10\n1 2 1 10\n");
}

// LRM 10.6.2: a forced variable keeps its value until it is released.
TEST_CASE("assoc traversal does not write through a force") {
    constexpr std::string_view src = R"(
        module m;
            int    aa[int], k, r;
            initial begin
                aa[10] = 0;
                force k = 55;
                r = aa.first(k); $display("%0d %0d", r, k);
                release k;
                r = aa.first(k); $display("%0d %0d", r, k);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 55\n1 10\n");
}

// first/last/next/prev answer from the array's current contents (LRM 7.9.4-7.9.7) after any inserts
// and deletes (LRM 7.9.2) made since an earlier traversal, including a delete of the entry just
// visited. iverilog 13 cannot parse an associative array.
TEST_CASE("assoc traversal reflects inserts and deletes made since an earlier traversal") {
    constexpr std::string_view src = R"(
        module m;
            int a[int];
            int k;
            task automatic walk();
                int w;
                if (a.first(w)) begin
                    do $write("%0d ", w); while (a.next(w));
                end
                $write("| ");
                if (a.last(w)) begin
                    do $write("%0d ", w); while (a.prev(w));
                end
                $display("n=%0d", a.num());
            endtask
            initial begin
                a[30] = 0; a[10] = 0; a[50] = 0; a[20] = 0; a[40] = 0;
                walk();
                a.delete(10); a.delete(40); a[5] = 0; a[35] = 0;
                walk();
                a.delete(50); a[60] = 0;
                walk();
                if (a.first(k)) begin
                    do begin $write("%0d ", k); a.delete(k); end while (a.next(k));
                end
                $display("n=%0d", a.num());
                walk();
                a[7] = 0; a[3] = 0;
                walk();
            end
        endmodule
    )";
    CHECK(run_capture(src) == "10 20 30 40 50 | 50 40 30 20 10 n=5\n"
                              "5 20 30 35 50 | 50 35 30 20 5 n=5\n"
                              "5 20 30 35 60 | 60 35 30 20 5 n=5\n"
                              "5 20 30 35 60 n=0\n"
                              "| n=0\n"
                              "3 7 | 7 3 n=2\n");
}

// LRM 7.9.1, 7.9.2: the index names an entry of the inner array, whatever the outer index is.
TEST_CASE("assoc nested variable-length keys: exists() and delete() name the inner entry") {
    // `k_t`, then two keys of different encoded lengths.
    constexpr std::pair<const char*, const char*> keys[] = {
        { "typedef struct { string s; int i; } k_t;", "a = '{\"a\", 1}; b = '{\"bee\", 2};" },
        { "typedef int k_t[$];", "a = '{1}; b = '{2, 3};" },
    };
    for (const auto& [type, init] : keys) {
        CAPTURE(type);
        const std::string src =
          std::string("module m;\n") + type + "\nk_t a, b; int vv[k_t][k_t];\ninitial begin\n" + init + R"(
                vv[a][a] = 5; vv[a][b] = 1; vv[b][a] = 7;
                $display("exists %0d %0d %0d", vv[a].exists(b), vv[b].exists(a), vv[b].exists(b));
                vv[a].delete(b);
                $display("delete %0d %0d %0d num %0d", vv[a][a], vv[a].exists(b), vv[b][a], vv[a].num());
            end
        endmodule
        )";
        CHECK(run_capture(src) == "exists 1 1 0\ndelete 5 0 7 num 1\n");
    }
}

// LRM 7.8.7 allocates a nonexistent element only for an assignment target or a ref
// actual. The receiver of a traversal or delete method is neither.
TEST_CASE("assoc nested: traversal and delete on an absent entry create nothing") {
    constexpr std::string_view src = R"(
        module m;
            int m[int][int];
            int t[int][int][int];
            int k, r;
            initial begin
                k = 42;
                r = m[1].first(k); $display("first r=%0d k=%0d num=%0d %0d", r, k, m.num(), m.exists(1));
                r = m[2].last(k);  $display("last r=%0d k=%0d num=%0d %0d", r, k, m.num(), m.exists(2));
                r = m[3].next(k);  $display("next r=%0d k=%0d num=%0d %0d", r, k, m.num(), m.exists(3));
                r = m[4].prev(k);  $display("prev r=%0d k=%0d num=%0d %0d", r, k, m.num(), m.exists(4));
                m[5].delete(1);    $display("delete(key) num=%0d %0d", m.num(), m.exists(5));
                m[6].delete();     $display("delete() num=%0d %0d", m.num(), m.exists(6));
                m[32'hx].delete(1); $display("delete x num=%0d", m.num());

                // Three levels: the outermost entry absent, then the middle one.
                r = t[1][2].first(k); t[1][2].delete(3); t[1][2].delete();
                $display("outer r=%0d num=%0d", r, t.num());
                t[4][5][6] = 1;
                r = t[4][7].first(k); t[4][7].delete(1); t[4][7].delete();
                $display("middle r=%0d num=%0d %0d v=%0d", r, t.num(), t[4].num(), t[4][5][6]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "first r=0 k=42 num=0 0\n"
                              "last r=0 k=42 num=0 0\n"
                              "next r=0 k=42 num=0 0\n"
                              "prev r=0 k=42 num=0 0\n"
                              "delete(key) num=0 0\n"
                              "delete() num=0 0\n"
                              "delete x num=0\n"
                              "outer r=0 num=0\n"
                              "middle r=0 num=1 1 v=1\n");
}

// The same for an absent entry that is a queue or dynamic array, or a struct holding
// containers. An assignment through an absent key still creates the entry (LRM 7.8.7).
TEST_CASE("assoc nested: delete() on an absent queue, dynamic array or struct entry creates nothing") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int q[$]; int aa[int]; } S;
            int aq[int][$];
            int ad[int][];
            S   as[int];
            int aqa[int][$][int];
            initial begin
                aq[1].delete(); aq[2].delete(0); ad[3].delete();
                as[4].q.delete(0); as[5].aa.delete(1);
                aqa[6][0].delete(1);
                $display("absent %0d %0d %0d %0d", aq.num(), ad.num(), as.num(), aqa.num());
                aq[2].push_back(7); aq[2].push_back(8); as[4].q.push_back(1);
                aq[2].delete(0); as[4].q.delete();
                $display("present %0d %0d, %0d %0d", aq.num(), aq[2][0], as.num(), as[4].q.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "absent 0 0 0 0\npresent 1 8, 1 0\n");
}

// LRM 9.4.3: a delete that changes an existing entry wakes what waits on the array.
TEST_CASE("assoc nested: deleting from an existing entry wakes waiters") {
    constexpr std::string_view src = R"(
        module m;
            class C; int m[int][int]; endclass
            C   c = new;
            int m[int][int];
            int t[int][int][int];
            int r[int][int];
            task automatic drop(ref int x[int][int]);
                x[1].delete(2);
            endtask
            initial begin
                m[1][2] = 1; m[1][3] = 1; t[1][2][3] = 1; c.m[1][2] = 1; r[1][2] = 1;
                #1 m[1].delete(2);
                #1 m[1].delete();
                #1 t[1][2].delete(3);
                #1 c.m[1].delete(2);
                #1 drop(r);
                #1 $finish;
            end
            initial begin wait (m[1].num() == 1); $display("delete(key) %0t", $time); end
            initial begin wait (m[1].num() == 0); $display("delete() %0t", $time); end
            initial begin wait (t[1][2].num() == 0); $display("three %0t", $time); end
            initial begin wait (c.m[1].num() == 0); $display("property %0t", $time); end
            initial begin wait (r[1].num() == 0); $display("ref %0t", $time); end
        endmodule
    )";
    CHECK(run_capture(src) == "delete(key) 1\ndelete() 2\nthree 3\nproperty 4\nref 5\n");
}

// A call that has nothing to assign allocates no entry (LRM 7.8.7), and one that has allocates
// every entry on the way (LRM 6.24.2, 8.16, 21.3.4, 21.6). The designs and the expected output are
// an independent author's, derived from the LRM alone.
TEST_CASE("assoc entry: a write that is not made allocates nothing") {
    SUBCASE("$cast") {
        constexpr std::string_view src = R"(
module top;
  class Base; endclass
  class Der extends Base; int v = 3; endclass
  typedef enum {red, green, blue} col_t;
  Der   c1 [int];
  Der   c2 [int][int];
  col_t e1 [int];
  col_t e2 [int][int];
  Base  b;
  Der   d, old;
  int   k, ok;
  initial begin
    b = new; k = 5; k = k + 5;
    ok = $cast(c1[1], b);
    $display("cls-fail  ok=%0d o=%0d e=%0d", ok, c1.num(), c1.exists(1));
    ok = $cast(c2[1][2], b);
    $display("cls-fail2 ok=%0d o=%0d e=%0d", ok, c2.num(), c2.exists(1));
    ok = $cast(e1[1], k);
    $display("enm-fail  ok=%0d o=%0d e=%0d", ok, e1.num(), e1.exists(1));
    ok = $cast(e2[1][2], k);
    $display("enm-fail2 ok=%0d o=%0d e=%0d", ok, e2.num(), e2.exists(1));
    old = new; old.v = 77;
    c1[5] = old; c2[5][6] = old; e1[5] = green; e2[5][6] = green;
    ok = $cast(c1[5], b);
    $display("cls-keep  ok=%0d o=%0d same=%0d v=%0d", ok, c1.num(), c1[5] == old, c1[5].v);
    ok = $cast(c2[5][6], b);
    $display("cls-keep2 ok=%0d o=%0d same=%0d", ok, c2.num(), c2[5][6] == old);
    ok = $cast(e1[5], k);
    $display("enm-keep  ok=%0d o=%0d v=%s", ok, e1.num(), e1[5].name());
    ok = $cast(e2[5][6], k);
    $display("enm-keep2 ok=%0d o=%0d v=%s", ok, e2.num(), e2[5][6].name());
    d = new; b = d; k = k - 8;
    ok = $cast(c1[1], b);
    $display("cls-ok    ok=%0d o=%0d e=%0d same=%0d v=%0d", ok, c1.num(), c1.exists(1), c1[1] == d, c1[1].v);
    ok = $cast(c2[1][2], b);
    $display("cls-ok2   ok=%0d o=%0d i=%0d same=%0d", ok, c2.num(), c2[1].num(), c2[1][2] == d);
    ok = $cast(e1[1], k);
    $display("enm-ok    ok=%0d o=%0d v=%s", ok, e1.num(), e1[1].name());
    ok = $cast(e2[1][2], k);
    $display("enm-ok2   ok=%0d o=%0d i=%0d v=%s", ok, e2.num(), e2[1].num(), e2[1][2].name());
    ok = $cast(c1[9], null);
    $display("null-ok   ok=%0d o=%0d e=%0d null=%0d", ok, c1.num(), c1.exists(9), c1[9] == null);
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(cls-fail  ok=0 o=0 e=0
cls-fail2 ok=0 o=0 e=0
enm-fail  ok=0 o=0 e=0
enm-fail2 ok=0 o=0 e=0
cls-keep  ok=0 o=1 same=1 v=77
cls-keep2 ok=0 o=1 same=1
enm-keep  ok=0 o=1 v=green
enm-keep2 ok=0 o=1 v=green
cls-ok    ok=1 o=2 e=1 same=1 v=3
cls-ok2   ok=1 o=2 i=1 same=1
enm-ok    ok=1 o=2 v=blue
enm-ok2   ok=1 o=2 i=1 v=blue
null-ok   ok=1 o=3 e=1 null=1
)");
    }
    SUBCASE("$sscanf") {
        constexpr std::string_view src = R"(
module top;
  int    s1 [int];
  int    s2 [int][int];
  string t1 [int];
  string t2 [int][int];
  int    n;
  initial begin
    n = $sscanf("abc", "%d", s1[1]);
    $display("nomatch  n=%0d o=%0d e=%0d", n, s1.num(), s1.exists(1));
    n = $sscanf("abc", "%d", s2[1][2]);
    $display("nomatch2 n=%0d o=%0d e=%0d", n, s2.num(), s2.exists(1));
    n = $sscanf("", "%d", s1[2]);
    $display("eof      n=%0d o=%0d e=%0d", n, s1.num(), s1.exists(2));
    n = $sscanf("", "%d", s2[2][3]);
    $display("eof2     n=%0d o=%0d e=%0d", n, s2.num(), s2.exists(2));
    n = $sscanf("5 abc", "%d %d", s1[3], s1[4]);
    $display("first    n=%0d o=%0d e3=%0d e4=%0d v=%0d", n, s1.num(), s1.exists(3), s1.exists(4), s1[3]);
    n = $sscanf("5 abc", "%d %d", s2[3][3], s2[4][4]);
    $display("first2   n=%0d o=%0d e3=%0d e4=%0d v=%0d", n, s2.num(), s2.exists(3), s2.exists(4), s2[3][3]);
    n = $sscanf("abc", "%d %s", s1[7], t1[7]);
    $display("strfail  n=%0d o=%0d to=%0d", n, s1.num(), t1.num());
    n = $sscanf("abc", "%d %s", s2[7][7], t2[7][7]);
    $display("strfail2 n=%0d o=%0d to=%0d", n, s2.num(), t2.num());
    n = $sscanf("", "%s", t1[8]);
    $display("streof   n=%0d to=%0d", n, t1.num());
    n = $sscanf("", "%s", t2[8][8]);
    $display("streof2  n=%0d to=%0d", n, t2.num());
    n = $sscanf("hello world", "%s", t1[1]);
    $display("strok    n=%0d to=%0d v=%s", n, t1.num(), t1[1]);
    n = $sscanf("hello world", "%s", t2[1][2]);
    $display("strok2   n=%0d to=%0d ti=%0d v=%s", n, t2.num(), t2[1].num(), t2[1][2]);
    n = $sscanf("42", "%d", s1[10]);
    $display("ok       n=%0d o=%0d v=%0d", n, s1.num(), s1[10]);
    n = $sscanf("42", "%d", s2[10][11]);
    $display("ok2      n=%0d o=%0d i=%0d v=%0d", n, s2.num(), s2[10].num(), s2[10][11]);
    s1[20] = 99; s2[20][21] = 99;
    n = $sscanf("abc", "%d", s1[20]);
    $display("keep     n=%0d o=%0d v=%0d", n, s1.num(), s1[20]);
    n = $sscanf("abc", "%d", s2[20][21]);
    $display("keep2    n=%0d o=%0d v=%0d", n, s2.num(), s2[20][21]);
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(nomatch  n=0 o=0 e=0
nomatch2 n=0 o=0 e=0
eof      n=-1 o=0 e=0
eof2     n=-1 o=0 e=0
first    n=1 o=1 e3=1 e4=0 v=5
first2   n=1 o=1 e3=1 e4=0 v=5
strfail  n=0 o=1 to=0
strfail2 n=0 o=1 to=0
streof   n=-1 to=0
streof2  n=-1 to=0
strok    n=1 to=1 v=hello
strok2   n=1 to=1 ti=1 v=hello
ok       n=1 o=2 v=42
ok2      n=1 o=2 i=1 v=42
keep     n=0 o=3 v=99
keep2    n=0 o=3 v=99
)");
    }
    SUBCASE("$value$plusargs and mailbox") {
        constexpr std::string_view src = R"(
module top;
  int    a1 [int];
  int    a2 [int][int];
  mailbox #(int) mb;
  int    n;
  initial begin
    n = $value$plusargs("ALLOC_ORACLE_NOSUCH=%d", a1[1]);
    $display("pa      n=%0d o=%0d e=%0d", n, a1.num(), a1.exists(1));
    n = $value$plusargs("ALLOC_ORACLE_NOSUCH=%d", a2[1][2]);
    $display("pa2     n=%0d o=%0d e=%0d", n, a2.num(), a2.exists(1));
    a1[5] = 88; a2[5][6] = 88;
    n = $value$plusargs("ALLOC_ORACLE_NOSUCH=%d", a1[5]);
    $display("pakeep  n=%0d o=%0d v=%0d", n, a1.num(), a1[5]);
    n = $value$plusargs("ALLOC_ORACLE_NOSUCH=%d", a2[5][6]);
    $display("pakeep2 n=%0d o=%0d v=%0d", n, a2.num(), a2[5][6]);
    mb = new;
    mb.put(42);
    n = mb.try_get(a1[6]);
    $display("tryget  ok=%0d o=%0d v=%0d mb=%0d", n > 0, a1.num(), a1[6], mb.num());
    mb.put(7);
    n = mb.try_peek(a2[6][7]);
    $display("trypeek ok=%0d o=%0d i=%0d v=%0d mb=%0d", n > 0, a2.num(), a2[6].num(), a2[6][7], mb.num());
    n = mb.try_get(a1[5]);
    $display("tryget2 ok=%0d v=%0d mb=%0d", n > 0, a1[5], mb.num());
    mb.put(9);
    n = mb.try_get(a2[8][9]);
    $display("tryget3 ok=%0d o=%0d i=%0d v=%0d mb=%0d", n > 0, a2.num(), a2[8].num(), a2[8][9], mb.num());
  end
endmodule
)";
        CHECK(run_capture(src) ==
              R"(pa      n=0 o=0 e=0
pa2     n=0 o=0 e=0
pakeep  n=0 o=1 v=88
pakeep2 n=0 o=1 v=88
tryget  ok=1 o=2 v=42 mb=0
trypeek ok=1 o=2 i=1 v=7 mb=1
tryget2 ok=1 v=7 mb=0
tryget3 ok=1 o=3 i=1 v=9 mb=0
)");
    }
}

TEST_CASE("assoc entry: a system call that writes its argument allocates every entry on the way") {
    std::string       src = R"(
module top;
  class Base; endclass
  class Der extends Base; int v = 3; endclass
  typedef enum {red, green, blue} col_t;
  string    ms [int][int];
  int       mi [int][int];
  Der       md [int][int];
  col_t     me [int][int];
  bit [7:0] mf [int][int];
  bit [7:0] mr [int][int];
  bit [7:0] g1 [int], r1 [int];
  Base b; Der d;
  int k, n, fd;
  initial begin
    $sformat(ms[1][2], "v=%0d", 5);
    $swrite(ms[3][4], "w=%0d", 6);
    $display("fmt    o=%0d i1=%0d i3=%0d %s %s", ms.num(), ms[1].num(), ms[3].num(), ms[1][2], ms[3][4]);
    n = $sscanf("12 34", "%d %d", mi[1][1], mi[2][2]);
    $display("scan   n=%0d o=%0d i=%0d,%0d v=%0d,%0d", n, mi.num(), mi[1].num(), mi[2].num(), mi[1][1], mi[2][2]);
    d = new; b = d;
    n = $cast(md[1][2], b);
    $display("castc  n=%0d o=%0d i=%0d v=%0d", n, md.num(), md[1].num(), md[1][2].v);
    k = 1; k = k + 1;
    n = $cast(me[1][2], k);
    $display("caste  n=%0d o=%0d i=%0d v=%s", n, me.num(), me[1].num(), me[1][2].name());
    fd = $fopen("@FILE@", "w"); $fwrite(fd, "a"); $fclose(fd);
    fd = $fopen("@FILE@", "r"); n = $fgets(mf[1][2], fd); $fclose(fd);
    $display("fgets  n=%0d o=%0d i=%0d v=%h", n, mf.num(), mf[1].num(), mf[1][2]);
    fd = $fopen("@FILE@", "r"); n = $fread(mr[1][2], fd); $fclose(fd);
    $display("fread  n=%0d o=%0d i=%0d v=%h", n, mr.num(), mr[1].num(), mr[1][2]);
    fd = $fopen("@FILE@", "r"); n = $fgets(g1[1], fd); $fclose(fd);
    $display("fgets1 n=%0d o=%0d v=%h", n, g1.num(), g1[1]);
    fd = $fopen("@FILE@", "r"); n = $fread(r1[1], fd); $fclose(fd);
    $display("fread1 n=%0d o=%0d v=%h", n, r1.num(), r1[1]);
  end
endmodule
)";
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".txt")).generic_string();
    for (size_t at; (at = src.find("@FILE@")) != std::string::npos;) {
        src.replace(at, 6, path);
    }
    const std::string out = run_capture(src);
    std::remove(path.c_str());
    CHECK(out ==
          R"(fmt    o=2 i1=1 i3=1 v=5 w=6
scan   n=2 o=2 i=1,1 v=12,34
castc  n=1 o=1 i=1 v=3
caste  n=1 o=1 i=1 v=blue
fgets  n=1 o=1 i=1 v=61
fread  n=1 o=1 i=1 v=61
fgets1 n=1 o=1 v=61
fread1 n=1 o=1 v=61
)");
}

// The same for a target that is only part of an entry. The first two calls convert nothing.
TEST_CASE("assoc entry: $sscanf into part of an entry") {
    CHECK(run_capture(R"(
module top;
  typedef struct { string s; bit [15:0] w; } st_t;
  bit [15:0] v[int]; int q[int][$]; st_t st[int]; string t[int]; int a[int];
  int n, calls;
  function automatic int key(int k); calls++; return k; endfunction
  initial begin
    n = $sscanf("qq", "%h", v[1][7:0]);                $display("select %0d %0d", n, v.num());
    n = $sscanf("qq", "%d", q[1][0]);                  $display("queue %0d %0d", n, q.num());
    n = $sscanf("qq 5", "%d %s", st[1].w, st[1].s);    $display("member %0d %0d", n, st.num());
    v[2] = 16'hffff; q[2].push_back(4); t[2] = "old";
    n = $sscanf("a5", "%h", v[1][7:0]);                $display("select %0d %0d %h", n, v.num(), v[1]);
    n = $sscanf("a5", "%h", v[2][7:0]);                $display("select %0d %0d %h", n, v.num(), v[2]);
    n = $sscanf("7", "%d", q[2][0]);                   $display("queue %0d %0d %0d", n, q.num(), q[2][0]);
    n = $sscanf("5 ab", "%d %s", st[1].w, st[1].s);    $display("member %0d %0d %0d %s", n, st.num(), st[1].w, st[1].s);
    n = $sscanf("", "%s", t[2]);                       $display("keep %0d %0d %s", n, t.num(), t[2]);
    n = $sscanf("5 6", "%d %d", a[1], a[1]);           $display("twice %0d %0d %0d", n, a.num(), a[1]);
    n = $sscanf("8", "%d", a[key(3)]);                 $display("index %0d %0d %0d", n, calls, a[3]);
  end
endmodule
)") == "select 0 0\nqueue 0 0\nmember 0 0\n"
       "select 1 2 00a5\nselect 1 2 ffa5\nqueue 1 1 7\nmember 2 1 5 ab\n"
       "keep -1 1 old\ntwice 2 1 6\nindex 1 1 8\n");
}

// The LRM does not say whether a read that gets nothing assigns its target (21.3.4.2, 21.3.4.4).
// Clotho leaves the target alone.
TEST_CASE("assoc entry: $fgets and $fread at end of file allocate nothing") {
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".txt")).generic_string();
    const std::string out = run_capture(R"(
module top;
  bit [7:0] a[int], b[int][int]; string s[int]; int n, fd;
  initial begin
    fd = $fopen(")" + path + R"(", "w"); $fclose(fd);
    fd = $fopen(")" + path + R"(", "r");
    n = $fgets(a[1], fd);    $display("%0d %0d", n, a.num());
    n = $fgets(b[1][2], fd); $display("%0d %0d", n, b.num());
    n = $fgets(s[1], fd);    $display("%0d %0d", n, s.num());
    n = $fread(a[1], fd);    $display("%0d %0d", n, a.num());
    n = $fread(b[1][2], fd); $display("%0d %0d", n, b.num());
    a[1] = 8'haa; s[1] = "old";
    n = $fgets(a[1], fd); n = $fread(a[1], fd); n = $fgets(s[1], fd);
    $display("%h %s", a[1], s[1]);
    $fclose(fd);
  end
endmodule
)");
    std::remove(path.c_str());
    CHECK(out == "0 0\n0 0\n0 0\n0 0\n0 0\naa old\n");
}

// The argument is a `ref` (LRM 15.4.6, 15.4.8), and passing an entry by reference allocates it
// (7.8.7), so an empty mailbox makes no difference. The index is evaluated once.
TEST_CASE("assoc entry: try_get and try_peek on an empty mailbox allocate the entry") {
    CHECK(run_capture(R"(
module top;
  typedef struct { int x; string s; int q[$]; } st_t;
  typedef int iq_t[$];
  mailbox #(int) mi = new; mailbox #(string) ms = new; mailbox #(st_t) mt = new; mailbox #(iq_t) mq = new;
  int i[int], ii[int][int]; string s[int]; st_t t[int]; iq_t q[int];
  int n, calls;
  function automatic int key(int k); calls++; return k; endfunction
  initial begin
    n = mi.try_get(i[1]);     $display("%0d %0d %0d", n, i.num(), i[1]);
    n = mi.try_peek(i[2]);    $display("%0d %0d %0d", n, i.num(), i[2]);
    n = mi.try_get(ii[1][2]); $display("%0d %0d %0d", n, ii.num(), ii[1].num());
    n = ms.try_get(s[1]);     $display("%0d %0d '%s'", n, s.num(), s[1]);
    n = mt.try_get(t[1]);     $display("%0d %0d %0d", n, t.num(), t[1].q.size());
    n = mq.try_get(q[1]);     $display("%0d %0d %0d", n, q.num(), q[1].size());
    i[1] = 5; s[1] = "ab"; t[1].x = 6; t[1].s = "cd"; t[1].q = {7, 8}; q[1] = {9, 10};
    n = mi.try_get(i[1]); n = ms.try_get(s[1]); n = mt.try_get(t[1]); n = mq.try_get(q[1]);
    $display("%0d %s %0d %s %0d %0d %0d %0d", i[1], s[1], t[1].x, t[1].s, t[1].q[0], t[1].q[1], q[1][0], q[1][1]);
    n = mi.try_get(i[key(3)]); mi.put(4); n = mi.try_get(i[key(4)]);
    $display("%0d %0d %0d", calls, i.num(), i[4]);
  end
endmodule
)") == "0 1 0\n0 2 0\n0 1 1\n0 1 ''\n0 1 0\n0 1 0\n5 ab 6 cd 7 8 9 10\n2 4 4\n");
}

// `a[i] += x` is `a[i] = a[i] + x` with the index evaluated once (LRM 11.4.1): the write goes to
// the element the index named, wherever the call on the right has moved it.
TEST_CASE("compound assignment to an element its right-hand side moves") {
    CHECK(run_capture(R"(
module top;
  typedef struct { int x; } e_t;
  int q[$]; int d[]; int aq[int][$]; e_t qe[$]; int fixed[2];
  function automatic int fq(); for (int i = 0; i < 1000; i++) q.push_back(i); return 10; endfunction
  function automatic int fd(); d = new[1000](d); return 10; endfunction
  function automatic int fa(); for (int i = 0; i < 1000; i++) aq[1].push_back(i); return 10; endfunction
  function automatic int fe(); e_t t; for (int i = 0; i < 1000; i++) qe.push_back(t); return 10; endfunction
  function automatic int ff(); fixed[1] = 3; return 10; endfunction
  initial begin
    q.push_back(1); d = new[1]; d[0] = 1; aq[1].push_back(1); qe.push_back('{1}); fixed[0] = 1;
    q[0] += fq(); d[0] += fd(); aq[1][0] += fa(); qe[0].x += fe(); fixed[0] += ff();
    $display("%0d %0d %0d %0d %0d", q[0], d[0], aq[1][0], qe[0].x, fixed[0]);
  end
endmodule
)") == "11 11 11 11 11\n");
}

// The same rule for an index the call on the right changes, for every kind of key.
TEST_CASE("assoc compound assignment evaluates its key once") {
    CHECK(run_capture(R"(
module top;
  typedef int iq_t[$];
  typedef struct { int i; } k_t;
  typedef struct { string s; int n; } ks_t;
  int as[string]; int ak[k_t]; int av[ks_t]; int aq[iq_t]; int ai[int];
  string ks; k_t kk; ks_t kv; iq_t kq; int ki;
  function automatic int bs(); ks = "b"; return 10; endfunction
  function automatic int bk(); kk.i = 2; return 10; endfunction
  function automatic int bv(); kv.s = "zz"; return 10; endfunction
  function automatic int bq(); kq.push_back(3); return 10; endfunction
  function automatic int bi(); ki = 2; return 10; endfunction
  initial begin
    ks = "a"; kk.i = 1; kv = '{"y", 1}; kq = {1, 2}; ki = 1;
    as[ks] = 1; ak[kk] = 1; av[kv] = 1; aq[kq] = 1; ai[ki] = 1;
    as[ks] += bs(); ak[kk] += bk(); av[kv] += bv(); aq[kq] += bq(); ai[ki] += bi();
    $display("%0d %0d %0d %0d %0d", as.num(), ak.num(), av.num(), aq.num(), ai.num());
    ks = "a"; kk.i = 1; kv = '{"y", 1}; kq = {1, 2};
    $display("%0d %0d %0d %0d %0d", as[ks], ak[kk], av[kv], aq[kq], ai[1]);
  end
endmodule
)") == "1 1 1 1 1\n11 11 11 11 11\n");
}

// LRM 6.16.2, 6.16.11 to 6.16.15.
TEST_CASE("assoc string entry: the methods and the assignment that write it") {
    CHECK(run_capture(R"(
module top;
  string s[int]; string m[int][int];
  initial begin
    s[1].itoa(42); s[2].hextoa(255); s[3].octtoa(8); s[4].bintoa(5); s[5].realtoa(1.5);
    s[6] = "ab"; s[6].putc(0, "x"); s[6][1] = "y"; m[1][2].itoa(7);
    $display("%s %s %s %s %s %0d", s[1], s[2], s[3], s[4], s[6], s.num());
    $display("%0d %0d %s", m.num(), m[1].num(), m[1][2]);
  end
endmodule
)") == "42 ff 10 101 xy 6\n1 1 7\n");
}

// A module variable of an unpacked array type is stored without what its elements cannot
// need, and is a key like any other: an element with an x or z bit makes the index invalid
// (LRM 7.8.4), and a key that is itself an entry is read first.
TEST_CASE("assoc keys that are array variables and entries of other arrays") {
    constexpr std::string_view src = R"(
        module m;
            typedef logic [7:0] bytes_t[4];
            typedef string names_t[2];
            typedef struct { string s; int i; } pair_t;
            logic [7:0] known[4], unknown[4], grid[2][4];
            string      names[2];
            pair_t      pairs[int], p;
            int         a[bytes_t], n[names_t], by_pair[pair_t];
            initial begin
                foreach (known[i]) known[i] = 8'(i + 1);
                unknown = known;
                grid[1] = known;
                a[known] = 7;
                $display("%0d %0d %0d", a[unknown], a[grid[1]], a.exists(grid[0]));
                unknown[2] = 8'b1x;
                a[unknown] = 8;
                $display("%0d %0d %0d", a.num(), a[unknown], a.exists(unknown));
                known[0] = 9;
                void'(a.last(known));
                $display("%0d %0d", known[0], known[3]);
                names[1] = "b"; n[names] = 3;
                names[0] = "a"; n[names] = 4;
                foreach (n[k]) $display("'%s' '%s' %0d", k[0], k[1], n[k]);
                p = '{"x", 1}; pairs[5] = p; by_pair[p] = 6;
                $display("%0d %0d", by_pair[pairs[5]], by_pair[pairs[6]]);
                by_pair[pairs[6]] = 2;
                p = '{"", 0};
                $display("%0d %0d", by_pair[p], pairs.num());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7 7 0\n"
                              "1 0 0\n"
                              "1 4\n"
                              "'' 'b' 3\n'a' 'b' 4\n"
                              "6 0\n"
                              "2 1\n");
}

// -- The key format of docs/design/containers.md, "Associative-array keys" --
//
// The order of a traversal, the collector's walk over a key and an address of $readmem all
// depend on these bytes, so they are pinned here. Expected values are worked out from that
// section, not taken from Clotho.
namespace {

// The bytes `table` gives the key stored at `key`, in hex; "invalid" for one with an x or z bit.
std::string key_bytes(const rt_key_table& table, const void* key) {
    rt_key_buf buf{};
    rt_key_buf_grow(&buf, buf.data, table.fixed_bytes + rt_key_buf_slack);
    const int64_t n   = rt_key_encode(&table, key, &buf);
    std::string   out = n < 0 ? "invalid" : "";
    for (int64_t i = 0; i < n; ++i) {
        out += std::format("{:02x}", buf.data[i]);
    }
    std::free(buf.data);
    return out;
}

rt_key_field one_field(uint32_t kind, uint64_t offset, uint64_t stride) {
    rt_key_field f{};
    f.kind   = kind;
    f.offset = offset;
    f.count  = 1;
    f.stride = stride;
    return f;
}

rt_key_table table_of(std::span<const rt_key_field> fields, uint64_t fixed_bytes) {
    return { rt_key_encode, fields.data(), fields.size(), fixed_bytes };
}

} // namespace

// "Integral keys are big-endian, with the sign bit flipped for a signed type": bit i of the
// value is bit i % 8 of the byte i / 8 from the end. Checked bit by bit at every width.
TEST_CASE("assoc key bytes: integral keys of every width, sign and state") {
    std::mt19937_64 rng(1);
    for (uint32_t width = 1; width <= 200; ++width) {
        for (const bool four : { false, true }) {
            for (const bool is_signed : { false, true }) {
                // A slot's word has the smallest size of 1, 2, 4, 8 and the multiples of 16 bytes.
                const uint32_t bits        = four ? 2 * width : width;
                const uint32_t word        = bits <= 64 ? std::bit_ceil((bits + 7) / 8) : (bits + 127) / 128 * 16;
                rt_key_field   f           = one_field(rt_key_field_bits, 0, word);
                f.width                    = width;
                f.word                     = word;
                f.four_state               = four;
                f.is_signed                = is_signed;
                const uint32_t       bytes = (width + 7) / 8;
                const rt_key_table   table = table_of({ &f, 1 }, bytes);
                std::vector<uint8_t> slot(word), expected(bytes);
                const auto           set = [](std::vector<uint8_t>& v, uint32_t bit, bool on) {
                    v[bit / 8] = static_cast<uint8_t>(v[bit / 8] | on << (bit % 8));
                };
                for (uint32_t i = 0; i < width; ++i) {
                    const bool on = (rng() & 1) != 0;
                    set(slot, i, on);
                    if (four) {
                        set(slot, width + i, on);
                    }
                    set(expected, 8 * (bytes - 1 - i / 8) + i % 8, on != (is_signed && i == width - 1));
                }
                std::string hex;
                for (const uint8_t b : expected) {
                    hex += std::format("{:02x}", b);
                }
                CAPTURE(width);
                CAPTURE(four);
                CAPTURE(is_signed);
                REQUIRE(key_bytes(table, slot.data()) == hex);
                std::vector<uint8_t> back(word, 0xff);
                rt_key_decode(&table, expected.data(), bytes, back.data(), nullptr);
                REQUIRE(back == slot);
                if (four) {
                    const uint32_t x = static_cast<uint32_t>(rng() % width);
                    slot[x / 8]      = static_cast<uint8_t>(slot[x / 8] ^ 1u << (x % 8));
                    REQUIRE(key_bytes(table, slot.data()) == "invalid");
                }
            }
        }
    }
}

TEST_CASE("assoc key bytes: strings, containers and repeated leaves") {
    rt_key_field byte_field       = one_field(rt_key_field_bits, 0, 1);
    byte_field.width              = 8;
    byte_field.word               = 1;
    const rt_key_table byte_table = table_of({ &byte_field, 1 }, 1);
    const uint8_t      zero[1]    = {};
    rt_elem_ops        byte_ops{};
    byte_ops.kind   = rt_elem_pod;
    byte_ops.stride = 1;
    byte_ops.proto  = zero;

    SUBCASE("a string is its length and its characters") {
        const rt_key_field f     = one_field(rt_key_field_string, 0, sizeof(rt_string));
        const rt_key_table table = table_of({ &f, 1 }, 4);
        rt_string          s{};
        CHECK(key_bytes(table, &s) == "00000000");
        rt_string_assign_bytes(&s, "a\0b", 3, nullptr);
        CHECK(key_bytes(table, &s) == "00000003610062");
        const std::string longer(1000, 'z');
        rt_string_assign_bytes(&s, longer.data(), longer.size(), nullptr);
        const std::string bytes = key_bytes(table, &s);
        CHECK(bytes.size() == 2 * 1004);
        CHECK(bytes.starts_with("000003e87a7a"));
        CHECK(bytes.ends_with("7a7a"));
        rt_string_deinit(&s);
    }
    SUBCASE("a queue is its count and its elements from the front, wherever its ring starts") {
        rt_key_field f             = one_field(rt_key_field_queue, 0, sizeof(rt_queue));
        f.inner                    = &byte_table;
        f.ops                      = &byte_ops;
        const rt_key_table table   = table_of({ &f, 1 }, 4);
        uint8_t            ring[4] = { 0x33, 0x44, 0x11, 0x22 };
        const rt_queue     wrapped{ ring, 2, 4, 4, 0 };
        CHECK(key_bytes(table, &wrapped) == "0000000411223344");
        const rt_queue empty{};
        CHECK(key_bytes(table, &empty) == "00000000");
    }
    SUBCASE("an associative array is its count and, in key order, each key's length, key and value") {
        rt_key_field f           = one_field(rt_key_field_assoc, 0, sizeof(rt_assoc));
        f.inner                  = &byte_table;
        f.ops                    = &byte_ops;
        const rt_key_table table = table_of({ &f, 1 }, 4);
        rt_assoc           a{};
        const auto         put = [&](std::string_view key, uint8_t value) {
            *static_cast<uint8_t*>(rt_assoc_put_ptr(&a,
                                                    &byte_ops,
                                                    reinterpret_cast<const uint8_t*>(key.data()),
                                                    static_cast<uint32_t>(key.size()),
                                                    nullptr)) = value;
        };
        put("zz", 7);
        put("b", 9);
        CHECK(key_bytes(table, &a) == "00000002"
                                      "000000016209"
                                      "000000027a7a07");
        rt_assoc_reset(&a, &byte_ops);
    }
    SUBCASE("the elements of an array follow each other, and those of a struct array stay together") {
        struct Pair {
            uint8_t  hi;
            uint16_t lo;
        };
        const Pair   pairs[2]         = { { 0x01, 0x0203 }, { 0x04, 0x0506 } };
        rt_key_field fields[2]        = { byte_field, one_field(rt_key_field_bits, offsetof(Pair, lo), 2) };
        fields[1].width               = 16;
        fields[1].word                = 2;
        const rt_key_table pair_table = table_of(fields, 3);
        rt_key_field       group      = one_field(rt_key_field_group, 0, sizeof(Pair));
        group.count                   = 2;
        group.inner                   = &pair_table;
        CHECK(key_bytes(table_of({ &group, 1 }, 0), pairs) == "010203040506");
        rt_key_field run       = byte_field;
        run.count              = 3;
        const uint8_t three[3] = { 9, 8, 7 };
        CHECK(key_bytes(table_of({ &run, 1 }, 3), three) == "090807");
    }
}

// The order those bytes give what a design declares: a signed member from its most negative
// value, a queue and a nested array by their count first, a struct array element by element.
TEST_CASE("assoc key order: struct and container keys traverse in the order of their bytes") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { logic signed [39:0] s; bit [64:0] u; } wide_t;
            typedef struct { byte b; bit [3:0] n; } cell_t;
            typedef struct { cell_t g[2]; shortint q[$]; int m[int]; } mixed_t;
            int     w[wide_t], x[mixed_t];
            mixed_t k;
            initial begin
                w['{1, 65'h1_0000_0000_0000_0000}] = 4;
                w['{1, 65'h0_ffff_ffff_ffff_ffff}] = 3;
                w['{-1, 65'd0}]                    = 2;
                w['{40'sh80_0000_0000, 65'd9}]     = 1;
                foreach (w[i]) $write("%0d ", w[i]);
                k.g = '{'{-1, 4'd2}, '{0, 4'd0}};
                k.q = '{-5, 1}; x[k] = 5;
                k.q = '{7};     x[k] = 4;
                k.q = '{-7};    x[k] = 3;
                k.m[-9] = 0;    x[k] = 3 + 100;
                k.g[0].n = 1;   x[k] = 2;
                k.g[0].b = -2;  x[k] = 1;
                foreach (x[i]) $write("%0d ", x[i]);
                $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 2 3 4 1 2 3 103 4 5 \n");
}

// `foreach` over an associative array and the entries under it (LRM 12.7.3), `inside` (11.4.13)
// and `$bits` (20.6.2, 6.24.3) cover every entry, whatever the index type. The checks are sums
// and membership, which do not depend on the order of the entries.
TEST_CASE("assoc: foreach, inside and $bits cover every entry for a key of any type") {
    struct Key {
        const char* name;
        const char* decl;   // typedef of key_t
        const char* first;  // one key
        const char* second; // another, longer where the type allows
    };
    constexpr Key keys[] = {
        { "integral", "typedef int key_t;", "5", "6" },
        { "string", "typedef string key_t;", "\"s\"", "\"longer\"" },
        { "unpacked struct", "typedef struct { int x; int y; } key_t;", "'{1, 2}", "'{1, 3}" },
        { "unpacked struct with a string",
          "typedef struct { string s; int y; } key_t;",
          "'{\"s\", 2}",
          "'{\"longer\", 2}" },
        { "fixed array", "typedef int key_t[2];", "'{1, 2}", "'{1, 3}" },
        { "dynamic array", "typedef int key_t[];", "'{1, 2}", "'{1, 2, 3}" },
        { "queue", "typedef int key_t[$];", "'{1, 2}", "'{1, 2, 3}" },
        { "associative array", "typedef int key_t[int];", "'{1: 2}", "'{1: 2, 3: 4}" },
    };
    for (const Key& key : keys) {
        CAPTURE(key.name);
        const std::string src = std::string("`define KEY ") + key.decl + "\n`define FIRST " + key.first +
                                "\n`define SECOND " + key.second + R"(
            module m;
                `KEY
                typedef int q_t[$];
                q_t a[key_t];       // foreach reaches a[i] through the key
                int b[key_t][int];  // and the entries of an entry
                int c[key_t];
                key_t k;
                int n, sum, deep;
                initial begin
                    k = `FIRST;  a[k] = '{5, 6};       b[k][3] = 9; c[k] = 7;
                    k = `SECOND; a[k] = '{10, 20, 30}; b[k][4] = 1; c[k] = 8;
                    foreach (a[i, j]) begin n++; sum += a[i][j] * (j + 1); end
                    foreach (b[i, j]) deep += j * b[i][j];
                    $display("%0d %0d %0d", n, sum, deep);
                    $display("%0d %0d %0d", 7 inside {c}, 8 inside {c}, 9 inside {c});
                    $display("%0d %0d", $bits(a), $bits(c));
                end
            endmodule
        )";
        CHECK(run_capture(src) == "5 157 31\n1 1 0\n160 64\n");
    }
}
