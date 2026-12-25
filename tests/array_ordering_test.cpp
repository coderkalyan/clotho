#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"

using namespace clotho;
using test::run_capture;

// shuffle() produces a permutation (LRM 7.12.2): sorting the shuffled array
// recovers the original, and the specific order is the process RNG's stable
// stream, seeded from the process index like $urandom (docs/LRM_NOTES.md, note 25). Both the exact
// permutation and the sort-recovers invariant are pinned.
TEST_CASE("dynamic array + queue shuffle is a stable permutation") {
    constexpr std::string_view src = R"(
        module m;
            int a[]; int q[$]; int i;
            initial begin
                a = new[6]; foreach (a[i]) a[i] = i;
                a.shuffle();
                $write("sh:"); foreach (a[i]) $write(" %0d", a[i]); $display;
                a.sort();
                $write("re:"); foreach (a[i]) $write(" %0d", a[i]); $display;
                for (i = 0; i < 5; i++) q.push_back(i);
                q.shuffle();
                $write("q:"); foreach (q[i]) $write(" %0d", q[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "sh: 2 3 1 4 0 5\nre: 0 1 2 3 4 5\nq: 0 4 1 2 3\n");
}

// shuffle draws from the frame RNG shared with $urandom: the process becomes a
// coroutine and the RNG state persists across activations (each posedge draws a
// fresh permutation) while the multiset is preserved (sum invariant).
TEST_CASE("shuffle in an always block keeps a per-process RNG") {
    constexpr std::string_view src = R"(
        module m;
            reg clk = 0; int a[]; int i, s;
            initial begin
                a = new[5]; foreach (a[i]) a[i] = i + 1;
                repeat (4) #5 clk = ~clk;
                $finish;
            end
            always @(posedge clk) begin
                a.shuffle();
                s = 0; foreach (a[i]) s += a[i];
                $display("sum=%0d a0=%0d", s, a[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "sum=15 a0=5\nsum=15 a0=3\n");
}

// shuffle() draws from the caller's RNG, which the call ABI threads into a
// subroutine body -- so a shuffle inside a task is the same permutation the
// caller would have produced inline (compare against the pinned first
// permutation above, which the same process index seeds).
TEST_CASE("shuffle inside a task uses the caller's RNG") {
    constexpr std::string_view src = R"(
        module m;
            int a[]; int i;
            task automatic mix(ref int v[]); v.shuffle(); endtask
            initial begin
                a = new[6]; foreach (a[i]) a[i] = i;
                mix(a);
                $write("sh:"); foreach (a[i]) $write(" %0d", a[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "sh: 2 3 1 4 0 5\n");
}

// Stability, in BOTH directions, with keys that tie and elements that do not.
// The rsort line is the one that catches an "ascending then reverse_run"
// implementation: reversing an ascending sort reverses each tie GROUP too, so it
// would answer "14 11 10 15 13 12" instead of keeping 10 11 14 / 12 13 15.
TEST_CASE("sort / rsort with a `with` clause are stable") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int key; int tag; } kv;
            kv q[$];
            task automatic fill();
                q.delete();
                q.push_back('{ key: 1, tag: 10 });
                q.push_back('{ key: 1, tag: 11 });
                q.push_back('{ key: 0, tag: 12 });
                q.push_back('{ key: 0, tag: 13 });
                q.push_back('{ key: 1, tag: 14 });
                q.push_back('{ key: 0, tag: 15 });
            endtask
            initial begin
                fill(); q.sort  with ( item.key );
                $write("asc: ");  foreach (q[i]) $write("%0d ", q[i].tag); $display;
                fill(); q.rsort with ( item.key );
                $write("desc: "); foreach (q[i]) $write("%0d ", q[i].tag); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "asc: 12 13 15 10 11 14 \ndesc: 10 11 14 12 13 15 \n");
}

// A bare sort() over a string element, which 7.12.2 admits because `<` / `>` /
// `==` are defined for a string. The clause's own string example uses reverse; the
// sorted and rsorted orders are the extension. iverilog cannot even parse
// `s.sort()` on a string array; verilator agrees with these lines.
TEST_CASE("sort / rsort a string element") {
    constexpr std::string_view src = R"(
        module m;
            string s[] = '{ "hello", "sad", "world" };
            string q[$];
            initial begin
                s.reverse; $write("rev: ");   foreach (s[i]) $write("%s ", s[i]); $display;
                s.sort;    $write("sort: ");  foreach (s[i]) $write("%s ", s[i]); $display;
                s.rsort;   $write("rsort: "); foreach (s[i]) $write("%s ", s[i]); $display;
                q.push_back("b"); q.push_back(""); q.push_back("ab"); q.push_back("b");
                q.sort;    $write("q: '");    foreach (q[i]) $write("%s'", q[i]); $display;
                q = '{"\377", "a"};
                q.sort;    $display("high: %0d", q[0] == "a");
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "rev: world sad hello \nsort: hello sad world \nrsort: world sad hello \nq: ''ab'b'b'\nhigh: 1\n");
}

// -- 4-state ordering (LRM 7.12.2 under 11.4.4's unknown rule) ---------------
//
// LRM 11.4.4 makes a relational compare with an unknown operand yield x, which
// is not an ordering at all -- feeding it to a comparison sort is an INCONSISTENT
// comparator, not merely an unspecified result. Clotho therefore defines a total
// order (docs/design/containers.md): an element or key carrying ANY x or z bit
// is "unknown", all unknowns are mutually equal, and unknown precedes every
// defined value ascending (so it follows every defined value descending). The
// sort is stable, which is what makes the position of mutually-equal unknowns
// deterministic rather than merely legal.
//
// Oracles: verilator 5.050 accepts these but fabricates a value -- it maps an
// unknown to 0 and sorts it as 0; iverilog 13 does not implement sort() at all.

// The shape that motivated 4-state ordering, transcribed: Accellera UVM
// `uvm_root.svh:827` sorts a queue of `uvm_cmdline_set_verbosity` HANDLES with
// `m_time_settings.sort() with ( item.offset )`, and that property is declared
// `time offset` (`uvm_cmdline_report.svh:179`) -- a 64-bit FOUR-STATE type, so
// the whole call used to be refused even with no unknown in sight. Two settings
// share an offset, so the tie pins stability at the full 64-bit width, and one
// carries an unknown offset (what an unparsed `+uvm_set_verbosity` leaves
// behind), which now has a defined place instead of a refusal.
TEST_CASE("sort with a `time` key (the UVM m_time_settings shape)") {
    constexpr std::string_view src = R"(
        module m;
            class uvm_cmdline_set_verbosity;
                string id;
                time   offset;
            endclass
            uvm_cmdline_set_verbosity m_time_settings[$];
            initial begin
                uvm_cmdline_set_verbosity s;
                s = new; s.id = "c"; s.offset = 64'd30;          m_time_settings.push_back(s);
                s = new; s.id = "a"; s.offset = 64'd10;          m_time_settings.push_back(s);
                s = new; s.id = "w"; s.offset = 64'hFFFF_FFFF_1; m_time_settings.push_back(s);
                s = new; s.id = "x"; s.offset = 64'bx;           m_time_settings.push_back(s);
                s = new; s.id = "b"; s.offset = 64'd10;          m_time_settings.push_back(s);
                if (m_time_settings.size() > 0) begin
                    m_time_settings.sort() with ( item.offset );
                end
                $write("asc:");
                foreach (m_time_settings[i]) $write(" %s=%0d", m_time_settings[i].id,
                                                               m_time_settings[i].offset);
                $display;
                m_time_settings.rsort() with ( item.offset );
                $write("desc:");
                foreach (m_time_settings[i]) $write(" %s", m_time_settings[i].id);
                $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "asc: x=x a=10 b=10 c=30 w=68719476721\ndesc: w c a b x\n");
}

// Placement: an unknown is below every defined value, so it sorts first ascending
// and last descending. The descending direction is ordered directly rather than
// by reversing an ascending sort -- a reverse would put the unknown first there
// too, and would flip the unknown tie group besides.
TEST_CASE("an unknown sorts first ascending and last descending") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a[$];
            initial begin
                a.push_back(8'd3); a.push_back(8'hxx); a.push_back(8'd1);
                a.sort();  $write("asc:");  foreach (a[i]) $write(" %h", a[i]); $display;
                a.rsort(); $write("desc:"); foreach (a[i]) $write(" %h", a[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "asc: xx 01 03\ndesc: 03 01 xx\n");
}

// x and z are NOT distinguished: every unknown compares equal to every other one,
// so the three unknown elements here are one tie group and stability is what
// decides their order -- input order, in both directions. An implementation that
// ranked z below x, or that ordered unknowns by their defined bits, would reorder
// them.
TEST_CASE("x and z are the same to the ordering, and stability keeps their order") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a[$];
            initial begin
                a.push_back(8'hzz); a.push_back(8'd7); a.push_back(8'hxx);
                a.push_back(8'hxz); a.push_back(8'd2);
                a.sort();  $write("asc:");  foreach (a[i]) $write(" %h", a[i]); $display;
                a.rsort(); $write("desc:"); foreach (a[i]) $write(" %h", a[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "asc: zz xx xz 02 07\ndesc: 07 02 zz xx xz\n");
}

// A value with SOME unknown bits is unknown wholesale, not sorted by the bits it
// does know. This is the case an implementation that compared the value (must)
// plane and only checked for an all-unknown word gets wrong: it would order
// `8'b0000_000x` next to `8'b0000_0000` and put `8'b1111_111x` last, instead of
// tying the two partial unknowns and putting both ahead of the defined value.
TEST_CASE("a partly unknown value is unknown wholesale") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] p[$];
            initial begin
                p.push_back(8'b0000_0000);
                p.push_back(8'b1111_111x);
                p.push_back(8'b0000_000x);
                p.sort();  $write("asc:");  foreach (p[i]) $write(" %b", p[i]); $display;
                p.rsort(); $write("desc:"); foreach (p[i]) $write(" %b", p[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "asc: 1111111x 0000000x 00000000\n"
                              "desc: 00000000 1111111x 0000000x\n");
}

// What decides is the COMPARED value's domain, not the container's. A 4-state key
// over a 2-state element hoists the element whose key is unknown; a 2-state key
// over an element that carries x/z in a field the key does not read hoists
// nothing, because no key is ever unknown.
TEST_CASE("4-state ordering follows the key, not the element") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { logic [7:0] v; int k; } rec;
            int         e[$];
            logic [3:0] key[$];
            rec         c[$];
            initial begin
                key.push_back(4'd2); key.push_back(4'bxx01); key.push_back(4'd1);
                e.push_back(0); e.push_back(1); e.push_back(2);
                e.sort() with ( key[item] );
                $write("k4:"); foreach (e[i]) $write(" %0d", e[i]); $display;
                c.push_back('{ v: 8'hxx, k: 2 });
                c.push_back('{ v: 8'h01, k: 1 });
                c.push_back('{ v: 8'hzz, k: 0 });
                c.sort() with ( item.k );
                $write("k2:"); foreach (c[i]) $write(" %h", c[i].v); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "k4: 1 2 0\nk2: zz 01 xx\n");
}

// A 4-state element wider than the 64-bit word the runtime comparator loads goes
// through the IR permutation sort, and needed nothing extra: the unknown test is
// one reduction of the whole unknown plane, at any width. The third value is
// unknown in its LOW half only, so it ties with the all-x one -- the any-bit rule
// holding across the limb boundary.
TEST_CASE("a 4-state element wider than 64 bits") {
    constexpr std::string_view src = R"(
        module m;
            logic [95:0] w[$];
            initial begin
                w.push_back(96'h5);
                w.push_back({96{1'bx}});
                w.push_back({48'd1, 48'bx});
                w.push_back(96'h1);
                w.sort();  $write("asc:");  foreach (w[i]) $write(" %h", w[i]); $display;
                w.rsort(); $write("desc:"); foreach (w[i]) $write(" %h", w[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "asc: xxxxxxxxxxxxxxxxxxxxxxxx 000000000001xxxxxxxxxxxx"
          " 000000000000000000000001 000000000000000000000005\n"
          "desc: 000000000000000000000005 000000000000000000000001"
          " xxxxxxxxxxxxxxxxxxxxxxxx 000000000001xxxxxxxxxxxx\n");
}

// The runtime comparator's plane decode is width arithmetic -- it reads
// `(2W+7)/8` bytes of the slot and masks W bits out of each half -- so the widths
// where that arithmetic changes shape are the ones worth pinning: 1 (both planes
// in one byte), 33 (the halves straddle a 32-bit boundary) and 64 (the mask is
// all ones and the packed word is a full 128 bits, which is `time`'s width).
// Also the only case here on a DYNAMIC ARRAY rather than a queue, since the two
// receivers reach the comparator through different entry points.
TEST_CASE("4-state ordering at the plane-decode width boundaries") {
    constexpr std::string_view src = R"(
        module m;
            logic        w1[$];
            logic [32:0] w33[$];
            logic [63:0] w64[];
            initial begin
                w1.push_back(1'b1); w1.push_back(1'bx); w1.push_back(1'b0); w1.push_back(1'bz);
                w1.sort(); $write("w1:"); foreach (w1[i]) $write(" %b", w1[i]); $display;
                w33.push_back(33'h1_0000_0000); w33.push_back({1'bx, 32'h0}); w33.push_back(33'h1);
                w33.sort(); $write("w33:"); foreach (w33[i]) $write(" %h", w33[i]); $display;
                w64 = new[3];
                w64[0] = 64'hFFFF_FFFF_FFFF_FFFF;
                w64[1] = {63'h0, 1'bz};
                w64[2] = 64'h2;
                w64.sort();  $write("w64:"); foreach (w64[i]) $write(" %h", w64[i]); $display;
                w64.rsort(); $write("r64:"); foreach (w64[i]) $write(" %h", w64[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "w1: x z 0 1\n"
                              "w33: x00000000 000000001 100000000\n"
                              "w64: 000000000000000Z 0000000000000002 ffffffffffffffff\n"
                              "r64: ffffffffffffffff 0000000000000002 000000000000000Z\n");
}

// Every element unknown means every pair a tie, so a stable sort is the identity
// -- in both directions. This is the whole ordering reduced to its degenerate
// case, and it is what makes the result reproducible rather than merely legal.
TEST_CASE("an all-unknown array keeps its order") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a[$];
            initial begin
                a.push_back(8'hxz); a.push_back(8'hzx); a.push_back(8'hx0);
                a.sort();  $write("asc:");  foreach (a[i]) $write(" %h", a[i]); $display;
                a.rsort(); $write("desc:"); foreach (a[i]) $write(" %h", a[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "asc: xz zx x0\ndesc: xz zx x0\n");
}

// LRM 7.12: a method iterates over the elements to evaluate the clause.
TEST_CASE("a `with` clause is evaluated once per element (LRM 7.12)") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int calls;
            function automatic int key(int v); calls++; return v; endfunction
            initial begin
                q.push_back(4); q.push_back(5); q.push_back(3); q.push_back(1);
                calls = 0;
                q.sort with ( key(item) );
                $write("q:"); foreach (q[i]) $write(" %0d", q[i]);
                $display(" calls=%0d", calls);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "q: 1 3 4 5 calls=4\n");
}

// An enum key orders by its base value (an enum is integral, so 7.12.2's
// relational operators are defined for it), and `item.index` inside a clause
// reads the element's ORIGINAL position -- the sort permutes an index vector, so
// the array it indexes has not moved yet.
TEST_CASE("sort with an enum key and with item.index") {
    constexpr std::string_view src = R"(
        module m;
            typedef enum int { LOW = 1, MID = 5, HIGH = 9 } lvl;
            lvl e[$];
            int q[$];
            initial begin
                e.push_back(HIGH); e.push_back(LOW); e.push_back(MID);
                e.sort with ( item );
                $write("e:"); foreach (e[i]) $write(" %0d", e[i]); $display;
                q.push_back(50); q.push_back(20); q.push_back(90);
                q.rsort with ( item.index );
                $write("q:"); foreach (q[i]) $write(" %0d", q[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "e: 1 5 9\nq: 90 20 50\n");
}

// A key expression that MUTATES the receiver. LRM 7.12 calls the result unpredictable.
// Clotho reads the number of elements once, before the first key, so what the clause pushes
// is not sorted; when the clause deletes elements, the ones that are left are sorted by the
// keys at their positions.
TEST_CASE("a `with` clause that mutates the receiver is bounded, not corrupting") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            function automatic int grow(int v); q.push_back(99); return v; endfunction
            initial begin
                q.push_back(5); q.push_back(3); q.push_back(8); q.push_back(1);
                q.sort with ( grow(item) );
                $write("n=%0d:", q.size()); foreach (q[i]) $write(" %0d", q[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=8: 1 3 5 8 99 99 99 99\n");
    CHECK(run_capture(R"(
        module m;
            int q[$];
            function automatic int shrink(int v); if (q.size() > 2) void'(q.pop_back()); return -v; endfunction
            initial begin
                q = '{5, 6, 7, 8};
                q.sort with ( shrink(item) );
                $display("%p", q);
            end
        endmodule
    )") == "'{6, 5}\n");
}

// That a fixed receiver reuses the existing machinery rather than duplicating
// it, pinned by results that would differ under any second implementation:
//
//  - x and z sort first ascending and last descending;
//  - the keyed forms are stable;
//  - `item.index` inside a keyed sort is the element's ORIGINAL declared index,
//    so an rsort by it reverses a non-zero-based array.
TEST_CASE("fixed-array ordering reuses the queue / dynamic-array machinery") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int key; int tag; } kv;
            kv          c[3:8];
            logic [7:0] fs[4];
            int         fa[4];
            int         calls;
            function automatic int key(int v); calls++; return v; endfunction
            initial begin
                fs[0]=8'd3; fs[1]=8'hxx; fs[2]=8'd1; fs[3]=8'd2;
                fs.sort();  $display("4state: %0h %0h %0h %0h", fs[0], fs[1], fs[2], fs[3]);
                fs.rsort(); $display("4rsort: %0h %0h %0h %0h", fs[0], fs[1], fs[2], fs[3]);

                c[3]='{1,10}; c[4]='{1,11}; c[5]='{0,12};
                c[6]='{0,13}; c[7]='{1,14}; c[8]='{0,15};
                c.sort  with ( item.key );
                $write("asc: ");  for (int k=3;k<=8;k++) $write("%0d ", c[k].tag); $display;
                c.rsort with ( item.key );
                $write("desc: "); for (int k=3;k<=8;k++) $write("%0d ", c[k].tag); $display;
                c.rsort with ( item.index );
                $write("byidx: "); for (int k=3;k<=8;k++) $write("%0d ", c[k].tag); $display;

                fa[0]=4; fa[1]=5; fa[2]=3; fa[3]=1;
                calls = 0;
                fa.sort with ( key(item) );
                $write("fa:"); foreach (fa[k]) $write(" %0d", fa[k]);
                $display(" calls=%0d", calls);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4state: xx 1 2 3\n"
                              "4rsort: 3 2 1 xx\n"
                              "asc: 12 13 15 10 11 14 \n"
                              "desc: 10 11 14 12 13 15 \n"
                              "byidx: 15 13 12 14 11 10 \n"
                              "fa: 1 3 4 5 calls=4\n");
}

// A fixed-array shuffle draws the SAME RNG stream as a dynamic-array shuffle,
// because it is the same runtime call (rt_dynarr_shuffle) on a mirror of the same
// length. The permutation below is the one "dynamic array + queue shuffle is a
// stable permutation" already pins for `int a[]` with six elements in the first
// process, and the trailing $urandom shows the stream left at the same point --
// so the two receivers cannot silently diverge into two Fisher-Yates loops.
TEST_CASE("fixed-array shuffle draws the dynamic-array RNG stream") {
    constexpr std::string_view fixed_src = R"(
        module m;
            int fa[6];
            initial begin
                for (int k = 0; k < 6; k++) fa[k] = k;
                fa.shuffle();
                $write("perm:"); foreach (fa[k]) $write(" %0d", fa[k]); $display;
                $display("next=%0d", $urandom);
            end
        endmodule
    )";
    constexpr std::string_view dyn_src   = R"(
        module m;
            int da[];
            initial begin
                da = new[6];
                for (int k = 0; k < 6; k++) da[k] = k;
                da.shuffle();
                $write("perm:"); foreach (da[k]) $write(" %0d", da[k]); $display;
                $display("next=%0d", $urandom);
            end
        endmodule
    )";
    const std::string          fixed_out = run_capture(fixed_src);
    CHECK(fixed_out == "perm: 2 3 1 4 0 5\nnext=88327031\n");
    CHECK(fixed_out == run_capture(dyn_src));
}

// The fixed-array-ordering mirror (lower_fixed_array_order) copies elements into
// a real dynamic array, so its element has to be one guard_container_element
// admits -- and now a chandle is. reverse()/shuffle() need no comparison (they
// move whole slots), so both work even though chandle has no ordering relation
// for sort() to use (see "ordering shapes Clotho still refuses loudly" above).
// libc malloc/free is the no-.so probe for a non-null chandle.
TEST_CASE("fixed-array reverse and shuffle work on chandle elements") {
    constexpr std::string_view src = R"(
        module m;
            import "DPI-C" function chandle malloc(input longint size);
            import "DPI-C" function void    free(input chandle p);
            chandle fa[3];
            chandle h0, h2;
            initial begin
                h0 = malloc(8);
                h2 = malloc(8);
                fa[0] = h0;
                fa[1] = null;
                fa[2] = h2;
                fa.reverse();
                $display("rev %0b %0b %0b", fa[0] == h2, fa[1] == null, fa[2] == h0);
                fa.shuffle();
                $display("shuf nulls=%0d present=%0b",
                         (fa[0]==null)+(fa[1]==null)+(fa[2]==null),
                         (fa[0]==h0 || fa[1]==h0 || fa[2]==h0) &&
                         (fa[0]==h2 || fa[1]==h2 || fa[2]==h2));
                free(h0);
                free(h2);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "rev 1 1 1\n"
                              "shuf nulls=1 present=1\n");
}

// -- Reals with a NaN (LRM 7.12.2; docs/LRM_NOTES.md note 48) ----------------
//
// `<` is false on a NaN, so the raw relation is not a strict weak order and the
// comparison sort over it is undefined: the numbers around a NaN came out
// misordered (57 inversions in 1000 elements, one NaN in seven). Clotho orders
// NaN after every number, all NaNs equal. Oracle: none -- the LRM does not say
// and iverilog does not implement the methods on reals; the property checked is
// the one that makes the answer defined: the numbers are in order, NaNs are
// together at the end (rsort: the start), and no element is lost.
TEST_CASE("sorting reals with a NaN orders the numbers and puts NaN last") {
    constexpr std::string_view src = R"(
        module m;
            real nan_v;
            real q[$];
            real d[];
            function automatic int check(input real a[$], input bit nan_first);
                int  bad = 0, nans = 0;
                bit  seen_num = 0, seen_nan = 0;
                real prev = 0.0;
                foreach (a[i]) begin
                    if (a[i] != a[i]) begin
                        nans++;
                        if (nan_first ? seen_num : 0) bad++;
                        seen_nan = 1;
                    end else begin
                        if (!nan_first && seen_nan) bad++;
                        if (seen_num && (nan_first ? a[i] > prev : a[i] < prev)) bad++;
                        seen_num = 1;
                        prev = a[i];
                    end
                end
                return bad * 1000 + nans;
            endfunction
            initial begin
                nan_v = $bitstoreal(64'h7FF8_0000_0000_0000);
                for (int i = 0; i < 300; i++)
                    q.push_back(i % 7 == 0 ? nan_v : real'((i * 37) % 41) - 20.0);
                d = new[300];
                foreach (d[i]) d[i] = q[i];
                q.sort();
                $display("sort %0d", check(q, 0));
                q.rsort();
                $display("rsort %0d", check(q, 1));
                d.sort();
                foreach (d[i]) q[i] = d[i];
                $display("dyn %0d", check(q, 0));
            end
        endmodule
    )";
    // 43 NaNs among 300 elements; no inversion, in either direction.
    CHECK(run_capture(src) == "sort 43\nrsort 43\ndyn 43\n");
}

// A NaN key follows every numeric key ascending, and NaN keys keep their input order.
TEST_CASE("sorting by a real key with a NaN") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int id; real k; } rec;
            rec q[$];
            real nan_v;
            initial begin
                nan_v = $bitstoreal(64'h7FF8_0000_0000_0000);
                q.push_back('{0, 3.0});
                q.push_back('{1, nan_v});
                q.push_back('{2, 1.0});
                q.push_back('{3, nan_v});
                q.push_back('{4, 2.0});
                q.sort() with (item.k);
                foreach (q[i]) $write(" %0d", q[i].id);
                $display;
                q.rsort() with (item.k);
                foreach (q[i]) $write(" %0d", q[i].id);
                $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == " 2 4 0 1 3\n 1 3 0 4 2\n");
}

// A shortreal element is a 4-byte float slot. The runtime comparator read eight
// bytes as a double, so a shortreal queue sorted by its neighbour's bits
// (`3 1 2 0.5` came back `0.5 2 3 1`). Oracle: none; the expectation is the
// numeric order of LRM 7.12.2.
TEST_CASE("sorting shortreals orders them numerically, NaN last") {
    constexpr std::string_view src = R"(
        module m;
            shortreal q[$];
            shortreal d[];
            shortreal nan_v;
            initial begin
                nan_v = shortreal'($bitstoreal(64'h7FF8_0000_0000_0000));
                q = '{3.0, 1.0, nan_v, 2.0, 0.5};
                q.sort();  foreach (q[i]) $write(" %g", q[i]); $display;
                q.rsort(); foreach (q[i]) $write(" %g", q[i]); $display;
                d = new[4];
                d[0] = 4.0; d[1] = -1.0; d[2] = 2.5; d[3] = 0.0;
                d.sort();  foreach (d[i]) $write(" %g", d[i]); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == " 0.5 1 2 3 nan\n nan 3 2 1 0.5\n -1 0 2.5 4\n");
}

// Ordering moves whole elements (LRM 7.12.2, 7.6), so an element that is an array keeps its own
// contents wherever it lands, and `item` in the `with` clause is that element.
TEST_CASE("sort, rsort and reverse move elements that are arrays (LRM 7.12.2)") {
    struct Element {
        const char* name;
        const char* decl; // typedef of e_t, an array of int with elements [0] and [1]
    };
    constexpr Element elements[] = {
        { "fixed array", "typedef int e_t[2];" },
        { "dynamic array", "typedef int e_t[];" },
        { "queue", "typedef int e_t[$];" },
    };
    struct Receiver {
        const char* decl;
        const char* size; // statements giving `a` three elements
    };
    constexpr Receiver receivers[] = {
        { "e_t a[$];", "repeat (3) a.push_back(t);" },
        { "e_t a[];", "a = new[3];" },
        { "e_t a[3];", "" },
    };
    for (const Element& elem : elements) {
        for (const Receiver& recv : receivers) {
            CAPTURE(elem.name);
            CAPTURE(recv.decl);
            const std::string src = std::string("`define ELEM ") + elem.decl + "\n`define ARRAY " + recv.decl +
                                    "\n`define SIZE " + recv.size + R"(
                module m;
                    `ELEM
                    `ARRAY
                    e_t t;
                    task show;
                        foreach (a[i]) $write("%0d:%0d ", a[i][0], a[i][1]);
                        $display;
                    endtask
                    initial begin
                        t = '{0, 0};
                        `SIZE
                        t = '{2, 20}; a[0] = t;
                        t = '{3, 30}; a[1] = t;
                        t = '{1, 10}; a[2] = t;
                        a.sort(x) with (x[0]);     show;
                        a.rsort(x) with (x[1]);    show;
                        a.reverse();               show;
                    end
                endmodule
            )";
            CHECK(run_capture(src) == "1:10 2:20 3:30 \n3:30 2:20 1:10 \n1:10 2:20 3:30 \n");
        }
    }
}

// Equal keys keep the order of their elements in rsort too (docs/design/containers.md). The
// two zeros are equal, and only their sign tells them apart.
TEST_CASE("sort and rsort keep the order of equal reals") {
    constexpr std::string_view src = R"(
        module m;
            real q[$], p[$];
            function automatic real zero(bit neg); return $bitstoreal({neg, 63'b0}); endfunction
            initial begin
                q = '{zero(0), 1.0, zero(1), -1.0, zero(1)};
                p = q;
                q.sort();  foreach (q[i]) $write(" %0h", $realtobits(q[i]) >> 60); $display;
                q = p;
                q.rsort(); foreach (q[i]) $write(" %0h", $realtobits(q[i]) >> 60); $display;
                q = p;
                q.rsort() with (item); foreach (q[i]) $write(" %0h", $realtobits(q[i]) >> 60); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == " b 0 8 8 3\n 3 0 8 8 b\n 3 0 8 8 b\n");
}

// Every way a key without x and z is stored: each width class, signed and unsigned, with 2 and 4 states, as
// the element and as the value of a clause. The keys differ in the top bits, only below them,
// or not at all, and the queue wraps around the end of its buffer. The design checks the order against the language's
// own `<`, and that equal keys keep their order.
TEST_CASE("sort agrees with the relational operators for every kind of key (LRM 7.12.2)") {
    const std::string        body = R"(
            typedef struct { key_t k; int id; } rec;
            rec   q[$], r;
            key_t d[$];
            int   bad;
            initial begin
                for (int i = 8; i < 64; i++) begin
                    r = '{make(i), i};
                    q.push_back(r);
                    d.push_back(r.k);
                end
                for (int i = 7; i >= 0; i--) begin
                    r = '{make(i), i};
                    q.push_front(r);
                    d.push_front(r.k);
                end
                q.sort() with (item.k);
                d.sort();
                for (int i = 1; i < q.size(); i++) begin
                    if (q[i].k < q[i-1].k || d[i] < d[i-1]) bad++;
                    if (q[i].k == q[i-1].k && q[i].id <= q[i-1].id) bad++;
                    if (q[i].k != d[i]) bad++;
                end
                q.sort() with (item.id);
                foreach (q[i]) if (q[i].id != i) bad++;
                q.rsort() with (item.k);
                d.rsort();
                for (int i = 1; i < q.size(); i++) begin
                    if (q[i].k > q[i-1].k || d[i] > d[i-1]) bad++;
                    if (q[i].k == q[i-1].k && q[i].id <= q[i-1].id) bad++;
                    if (q[i].k != d[i]) bad++;
                end
                $display("%0d bad of %0d, %0d", bad, q.size(), d.size());
            end
        endmodule
    )";
    std::vector<std::string> keys;
    for (const char* state : { "bit", "logic" }) {
        for (const char* sign : { "signed", "unsigned" }) {
            for (const int width : { 1, 7, 8, 16, 31, 32, 33, 63, 64, 65, 127, 128, 129, 200 }) {
                const std::string w = std::to_string(width);
                keys.push_back(std::string("typedef ") + state + " " + sign + " [" + w +
                               "-1:0] key_t;\n"
                               "function automatic key_t make(int i);\n"
                               "  key_t v = key_t'(i * 7 % 5);\n"
                               "  if (i % 3 == 0) v[" +
                               w +
                               "-1] = 1;\n"
                               "  if (i % 4 == 0) v[" +
                               w +
                               "/2] = 1;\n"
                               "  return v;\n"
                               "endfunction\n");
            }
        }
    }
    keys.push_back(
      "typedef real key_t; function automatic key_t make(int i); return (i * 7 % 5 - 2) * 1.5e10; endfunction\n");
    keys.push_back(
      "typedef shortreal key_t; function automatic key_t make(int i); return (i * 7 % 5 - 2) * 0.5; endfunction\n");
    // Strings that differ in their first eight characters, after them, or in length.
    keys.push_back("typedef string key_t; function automatic key_t make(int i);\n"
                   "  return i % 3 == 0 ? $sformatf(\"%0d\", i * 7 % 5)\n"
                   "       : i % 3 == 1 ? $sformatf(\"the same start %0d\", i * 7 % 5)\n"
                   "       : $sformatf(\"the same\");\n"
                   "endfunction\n");
    for (const std::string& key : keys) {
        CAPTURE(key);
        CHECK(run_capture("module m;\n" + key + body) == "0 bad of 64, 64\n");
    }
}

// LRM 7.12.2 sorts by the element type's relational operators, so a signed array of any kind
// has its negative elements first.
TEST_CASE("sort of a fixed-size array compares signed elements as signed (LRM 7.12.2)") {
    constexpr std::string_view src = R"(
        module m;
            int                  a[3];
            logic signed   [7:0] b[3];
            byte unsigned        c[3];
            initial begin
                a = '{-1, 3, -5};  a.sort();  $display("%0d %0d %0d", a[0], a[1], a[2]);
                b = '{-1, 3, -5};  b.rsort(); $display("%0d %0d %0d", b[0], b[1], b[2]);
                c = '{255, 3, 251}; c.sort(); $display("%0d %0d %0d", c[0], c[1], c[2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "-5 -1 3\n3 -1 -5\n3 251 255\n");
}

// LRM 13.5.2 lists the operations that make a reference to an element outdated, and an
// ordering method is not one of them. Clotho keeps the reference at its position.
TEST_CASE("a ref to an element stays valid across the ordering methods (LRM 13.5.2)") {
    // The second queue wraps around the end of its buffer.
    const char* const arrays[][2] = {
        { "int q[$]", "q = '{3, 1, 2};" },
        { "int q[$]", "q.push_back(1); q.push_back(2); q.push_front(3);" },
        { "int q[]", "q = '{3, 1, 2};" },
    };
    for (const auto& [array, fill] : arrays) {
        CAPTURE(array);
        CAPTURE(fill);
        CHECK(run_capture(std::string("module m;\n") + array + R"(;
            task automatic hold(ref int r);
                q.sort();               $write("%0d ", r);
                q.rsort();              $write("%0d ", r);
                q.reverse();            $write("%0d ", r);
                q.sort() with (-item);  $write("%0d ", r);
                q.shuffle();            $write("%0b ", r == q[0]);
                r = 9;                  $display("%0d", q[0]);
            endtask
            initial begin )" +
                          fill + R"( hold(q[0]); end
        endmodule
    )") == "1 3 1 3 1 9\n");
    }
    // The elements hold containers, which move with them.
    CHECK(run_capture(R"(
        module m;
            typedef struct { int k; int inner[$]; } rec;
            rec q[$];
            task automatic hold(ref rec r);
                q.sort() with (item.k);
                r.inner.push_back(5);
                $display("%0d %p, %0d %p", q[0].k, q[0].inner, q[1].k, q[1].inner);
            endtask
            initial begin
                q = '{'{2, '{20, 21}}, '{1, '{10}}};
                hold(q[0]);
            end
        endmodule
    )") == "1 '{10, 5}, 2 '{20, 21}\n");
}

// A process that waits for an element sees the order change.
TEST_CASE("sort with a `with` clause wakes a reader of an element") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            initial begin
                q = '{3, 1, 2};
                #1 q.sort() with (item);
            end
            initial begin
                #0 wait (q[0] == 1);
                $display("%0t %p", $time, q);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 '{1, 2, 3}\n");
}

// An x or z in any word of a key makes it unknown, which Clotho sorts first ascending
// (docs/design/containers.md).
TEST_CASE("an unknown bit in the top word of a wide key makes the key unknown") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { logic [95:0] k; int id; } rec;
            rec          q[$];
            logic [95:0] d[$];
            initial begin
                q = '{'{96'd5, 0}, '{{1'bx, 95'h0}, 1}, '{96'd3, 2}, '{{32'h0, 1'bz, 63'h0}, 3}};
                foreach (q[i]) d.push_back(q[i].k);
                q.sort() with (item.k);  foreach (q[i]) $write(" %0d", q[i].id); $display;
                q.rsort() with (item.k); foreach (q[i]) $write(" %0d", q[i].id); $display;
                d.sort();                foreach (d[i]) $write(" %b", $isunknown(d[i])); $display;
            end
        endmodule
    )";
    CHECK(run_capture(src) == " 1 3 2 0\n 0 2 1 3\n 1 1 0 0\n");
}

TEST_CASE("reals that differ only in their low bits are ordered") {
    constexpr std::string_view src = R"(
        module m;
            real q[$];
            initial begin
                q = '{1.0 + 2.0**-40, 1.0, 1.0 - 2.0**-40};
                q.sort();
                $display("%b %b", q[0] < q[1], q[1] < q[2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1\n");
}

// The keys made so far are kept while the clause runs, also when it sorts.
TEST_CASE("a `with` clause that sorts an array of its own") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            function automatic int key(int v);
                int t[$];
                t = '{v, 0, 9};
                t.sort() with (-item);
                return t[1];
            endfunction
            initial begin
                q = '{3, 1, 2};
                q.sort() with (key(item));
                $display("%p", q);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "'{1, 2, 3}\n");
}

// A method that changes its object needs one that may be changed, as an assignment does (6.20,
// 10.4, 11.4.11), and so does the seed $random writes back (20.14.1).
TEST_CASE("a method cannot change a constant, a net or the value of an operator") {
    for (const char* const stmt : {
           "K.sort()",
           "cq.reverse()",
           "cq.push_back(1)",
           "void'(cq.pop_front())",
           "cq.insert(0, 1)",
           "cq.delete()",
           "cd.delete()",
           "cd.shuffle()",
           "ca.delete()",
           "cs.putc(0, \"z\")",
           "cs.itoa(1)",
           "cs.realtoa(1.0)",
           "w.reverse()",
           "(c ? x : y).sort()",
           "void'($random(k))",
           "void'($random(5))",
         }) {
        const LowerResult r = lower_text(std::format(
          "module m; localparam int K[2] = '{{2, 1}}; const int cq[$] = {{2, 1}}; const int cd[] = new[2]; "
          "const int ca[int] = '{{1: 2}}; const string cs = \"ab\"; const int k = 3; wire [3:0] w [2]; bit c; "
          "class C; const int fixed[$] = '{{2, 1}}; endclass C h = new; function C get(); return h; endfunction "
          "int x[2], y[2]; initial {}; endmodule",
          stmt));
        INFO(stmt);
        CHECK_FALSE(r.ok);
        CHECK(std::ranges::any_of(r.diagnostics, [](const Diagnostic& d) {
            return d.severity == Severity::Error && d.reason == ErrorReason::Illegal;
        }));
    }
}

// A function's result is a variable of its own (13.4.1), and a const handle keeps its object
// changeable (6.20.6). A call of $random without a seed writes nothing (20.14.1).
TEST_CASE("a method may change a call's result, its parts, and what a const handle refers to") {
    const LowerResult r = lower_text(R"(
        module m;
            typedef int q_t[$];
            class C;
                int q[$];
                const int fixed[$];
                function new();
                    fixed.push_back(1);
                endfunction
            endclass
            function q_t f();
                f = {2, 1};
            endfunction
            const C c = new;
            integer seed = 1;
            initial begin
                f().sort();
                c.q.sort();
                $display($random(seed));
                g().q.sort();
            end
            typedef struct { int q[$]; } s_t;
            function s_t g();
            endfunction
            wire [31:0] w = $random;
            int qs[2][$];
            int i = 1;
            int y;
            assign y = qs[i].pop_front();
        endmodule
    )");
    CHECK_MESSAGE(r.ok, r.diagnostic_text());
}

// A method that writes its object counts as an assignment of it, and $random reads its seed.
TEST_CASE("a method that writes a queue assigns it") {
    const LowerResult r = lower_text(R"(
        module m;
            int q[$];
            string s;
            int seed = 1;
            initial begin
                q.push_back(1);
                s.itoa(2);
                $display("%p %s %d", q, s, $random(seed));
            end
        endmodule
    )");
    CHECK_MESSAGE(r.ok, r.diagnostic_text());
    CHECK_MESSAGE(r.diagnostics.empty(), r.diagnostic_text());
}

// A variable an array method reads only in its `with` clause (LRM 7.12) is read by the
// statement: `always_comb`, `@*` and `wait` follow it (9.2.2.2.1, 9.4.2.2, 9.4.3).
TEST_CASE("array methods: a read in a with clause is waited on") {
    const std::string out = test::run_capture(R"(
        module m;
            int a[2] = '{1, 2};
            int k = 1, total, total_star;
            int found[$];
            always_comb total = a.sum(x) with (x * k);
            always @* total_star = a.sum(x) with (x * k);
            always_comb found = a.find(x) with (x > k);
            initial begin wait (a.sum(x) with (x * k) == 30) $display("woke"); end
            initial begin
                #1 k = 10;
                #1 $display("%0d %0d %0d", total, total_star, found.size());
            end
        endmodule
    )");
    CHECK(out == "woke\n30 30 0\n");
}
