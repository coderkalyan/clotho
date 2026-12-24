#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors queue_test.cpp / dynamic_array_test.cpp).
// Ordering results (LRM 7.12.2 reverse / sort / rsort) are hand-checkable and,
// where iverilog supports the method, oracle-matched.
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

} // namespace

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

// The key is evaluated once per element per COMPARISON, not once per element into
// a key buffer. This pins that choice: a side-effecting clause observes the
// per-comparison count, so switching to precomputed keys later has to change this
// number deliberately rather than silently.
TEST_CASE("a `with` clause key is evaluated per comparison") {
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
    CHECK(run_capture(src) == "q: 1 3 4 5 calls=8\n");
}

// A key expression that ALLOCATES on every evaluation, over enough elements and
// comparisons to run the collector. The regression this pins is the one a runtime
// comparator calling back into generated code would have had: no raw pointer into
// the element buffer is held across the clause, because every element access
// re-resolves through elem_select. Class objects are collected
// (docs/design/garbage-collection.md) while a container payload is malloc'd
// (Gc.h:333), so neither can move under the sort.
TEST_CASE("sort with an allocating key survives collection") {
    constexpr std::string_view src = R"(
        module m;
            class node;
                int id;
                function new(int i); id = i; endfunction
                function string name(); return $sformatf("n%03d", 400 - id); endfunction
            endclass
            node q[$];
            node n;
            int  i;
            initial begin
                for (i = 0; i < 200; i++) begin
                    n = new(i);
                    q.push_back(n);
                end
                q.sort with ( item.name() );
                $display("%s %s %0d", q[0].name(), q[199].name(), q.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n201 n400 200\n");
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

// A key expression that MUTATES the receiver. 7.12.2 is silent, so clotho defines
// it rather than corrupting memory: the element count is snapshotted at entry (the
// rule foreach uses for its bound), so the sort orders exactly the elements that
// were there and anything the clause pushes stays past them. Nothing dangles,
// because every access re-resolves through the handle.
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
    CHECK(run_capture(src) == "n=14: 1 3 5 8 99 99 99 99 99 99 99 99 99 99\n");
}

// That a fixed receiver reuses the existing machinery rather than duplicating
// it, pinned by results that would differ under any second implementation:
//
//  - the 4-state total order (unknown first ascending, last descending) comes
//    out of the runtime comparator sort_run4 -- the bare integral form still
//    takes the runtime fast path, on the mirror;
//  - the keyed forms are STABLE and cost the same number of clause evaluations
//    as the queue receiver ("sort / rsort with a `with` clause are stable" and
//    "a `with` clause key is evaluated per comparison" pin 12/13/15/10/11/14 and
//    calls=8 for a queue; the same numbers here mean the same merge sort);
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
                              "fa: 1 3 4 5 calls=8\n");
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

// The keyed form is a stable merge sort in generated code, not the runtime
// comparator, so it needs its own NaN rule: a NaN key follows every numeric key
// ascending, and NaN keys keep their input order.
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
