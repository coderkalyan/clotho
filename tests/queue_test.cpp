#include <doctest/doctest.h>

#include <cstdio>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/raw_ostream.h>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Codegen.h"
#include "ir/Jit.h"
#include "ir/llvm/RuntimeBitcode.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors dynamic_array_test.cpp).
// Expectations are cross-checked against iverilog (the LRM 7.10 oracle) except
// where noted: iverilog's 2-state queue support crashes and its `int` queue is
// internally 4-state, so empty/out-of-range defaults use a 4-state (`logic`)
// element for the oracle and a separate 2-state check for the LRM default.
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

// A design the frontend must refuse, and the guard text it must name.
void expect_fail(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CAPTURE(r.diagnostic_text());
    CHECK(r.diagnostic_text().find(needle) != std::string::npos);
}

// The optimized LLVM IR of `source`.
std::string emit_ir(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    std::string              text;
    llvm::raw_string_ostream os(text);
    REQUIRE(ir::emit_llvm(*r.module, os));
    return text;
}

} // namespace

// push_back / push_front append at the tail / head; size() counts; q[i] reads
// the element at logical position i; q[$] is the last element (LRM 7.10.2).
TEST_CASE("queue push/size/index") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            initial begin
                q.push_back(10);
                q.push_back(20);
                q.push_front(5);
                $display("size=%0d q0=%0d q1=%0d q2=%0d", q.size(), q[0], q[1], q[2]);
                $display("last=%0d", q[$]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "size=3 q0=5 q1=10 q2=20\nlast=20\n");
}

// pop_front / pop_back remove and return the head / tail; insert places before
// a position; delete(i) removes one element; delete() clears (LRM 7.10.2).
TEST_CASE("queue pop/insert/delete") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int a, b;
            initial begin
                q.push_back(1); q.push_back(2); q.push_back(3);
                a = q.pop_front();
                b = q.pop_back();
                $display("a=%0d b=%0d size=%0d mid=%0d", a, b, q.size(), q[0]);
                q.insert(0, 100);
                q.insert(q.size(), 200);
                $display("s=%0d q0=%0d q1=%0d q2=%0d", q.size(), q[0], q[1], q[2]);
                q.delete(1);
                $display("after del s=%0d q0=%0d q1=%0d", q.size(), q[0], q[1]);
                q.delete();
                $display("after clear s=%0d", q.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "a=1 b=3 size=1 mid=2\n"
          "s=3 q0=100 q1=2 q2=200\n"
          "after del s=2 q0=100 q1=200\n"
          "after clear s=0\n");
}

// The item of insert(), push_front() and push_back() is an input argument (LRM 7.10.2.2, .6,
// .7), so it has the value it had before the queue changed (13.5.1), also when it is an
// element of that queue. The sizes pass every point where the queue's storage could grow.
TEST_CASE("queue methods take an element of the same queue, at every position and size") {
    // A string owns storage of its own. A struct of plain integers does not, and is copied
    // as bytes.
    constexpr std::string_view of_string = R"(
        module m;
            typedef string elem_t;
            function automatic elem_t name(int i);
                return $sformatf("element %0d, long enough to live on the heap", i);
            endfunction
    )";
    constexpr std::string_view of_struct = R"(
        module m;
            typedef struct { int a; int b; } elem_t;
            function automatic elem_t name(int i);
                return '{i, ~i};
            endfunction
    )";
    constexpr std::string_view body      = R"(
            elem_t q[$];
            int    calls = 0;
            // name(0) .. name(n-1), built from the middle outwards or with one extra popped.
            task automatic build(int n, int spare);
                q.delete();
                if (spare != 0) begin
                    for (int i = 0; i <= n; i++) q.push_back(name(i));
                    void'(q.pop_back());
                end else begin
                    for (int i = n / 2; i < n; i++) q.push_back(name(i));
                    for (int i = n / 2 - 1; i >= 0; i--) q.push_front(name(i));
                end
            endtask
            task automatic check(string what, int n, int p, int k);
                bit ok;
                ok = q.size() == n + 1;
                for (int j = 0; ok && j <= n; j++)
                    ok = q[j] == name(j < p ? j : j == p ? k : j - 1);
                calls++;
                if (!ok) $display("%s n=%0d p=%0d k=%0d: %p", what, n, p, k, q);
            endtask
            initial begin
                for (int n = 1; n <= 17; n++)
                    for (int s = 0; s < 2; s++)
                        for (int k = 0; k < n; k++) begin
                            for (int p = 0; p <= n; p++) begin
                                build(n, s); q.insert(p, q[k]); check("insert", n, p, k);
                            end
                            build(n, s); q.push_front(q[k]); check("push_front", n, 0, k);
                            build(n, s); q.push_back(q[k]);  check("push_back", n, n, k);
                        end
                $display("%0d calls", calls);
            end
        endmodule
    )";
    // 2 * the sum of n * n + 3 * n
    CHECK(run_capture(std::string(of_string) + std::string(body)) == "4488 calls\n");
    CHECK(run_capture(std::string(of_struct) + std::string(body)) == "4488 calls\n");
}

TEST_CASE("queue methods take an element of the same queue, however it is named") {
    constexpr std::string_view src = R"(
        module m;
            class C; string q[$]; endclass
            typedef struct { int id; string name; } rec_t;
            string q[$], full[$];
            rec_t  r[$];
            int    qq[$][$];
            int    one = 1;
            C      c, d;
            task automatic dup(ref string s);
                q.insert(0, s);
            endtask
            initial begin
                full = '{"a", "b", "c", "d"}; full.insert(4, full[0]); $display("full %p", full);
                q = '{"a", "b"}; q.push_back(q[$]);                  $display("last %p", q);
                q = '{"a", "b"}; q.push_back(q[2]);                  $display("none back %p", q);
                q = '{"a", "b"}; q.insert(0, q[2]);                  $display("none insert %p", q);
                q.delete();      q.push_back(q[0]);                  $display("empty %p", q);
                q = '{"a", "b"}; q.insert(0, one ? q[1] : q[0]);     $display("cond %p", q);
                q = '{"a", "b"}; dup(q[1]);                          $display("ref %p", q);
                c = new; d = c;
                c.q = '{"a", "b"}; c.q.insert(0, d.q[1]);            $display("handle %p", c.q);
                q = '{"a", "b", "c"}; q.push_back(q.pop_front());    $display("pop %p", q);
                q = '{"abc"}; q.push_back(q[0]); q[0].putc(0, "Z");  $display("own %p", q);
                r.push_back('{id: 1, name: "one"});
                r.push_back('{id: 2, name: "two"});
                r.insert(0, '{id: r[1].id, name: r[0].name});        $display("members %p", r);
                qq = '{ '{1, 2, 3} }; qq.insert(0, qq[0][1:2]);      $display("slice %p", qq);
            end
        endmodule
    )";
    // A missing element reads as the default of its type (LRM 7.10.1, Table 7-1).
    CHECK(run_capture(src) == "full '{\"a\", \"b\", \"c\", \"d\", \"a\"}\n"
                              "last '{\"a\", \"b\", \"b\"}\n"
                              "none back '{\"a\", \"b\", \"\"}\n"
                              "none insert '{\"\", \"a\", \"b\"}\n"
                              "empty '{\"\"}\n"
                              "cond '{\"b\", \"a\", \"b\"}\n"
                              "ref '{\"b\", \"a\", \"b\"}\n"
                              "handle '{\"b\", \"a\", \"b\"}\n"
                              "pop '{\"b\", \"c\", \"a\"}\n"
                              "own '{\"Zbc\", \"abc\"}\n"
                              "members '{'{id:2, name:\"one\"}, '{id:1, name:\"one\"}, '{id:2, name:\"two\"}}\n"
                              "slice '{'{2, 3}, '{1, 2, 3}}\n");
}

TEST_CASE("queue methods take an element of the same queue, of every kind of type") {
    constexpr std::string_view src = R"(
        `define RUN(Q, A, B) \
            Q.push_back(A); Q.push_back(B); \
            Q.insert(0, Q[1]); \
            repeat (6) Q.push_back(Q[0]); \
            Q.push_front(Q[1]); \
            foreach (Q[i]) $write("%s", Q[i] == A ? "A" : Q[i] == B ? "B" : "?"); \
            $display("");
        module m;
            class K; int v; endclass
            typedef struct { int a; int b; } pair_t;
            typedef struct { int id; string name; } rec_t;
            typedef struct { byte pad[600]; int id; } wide_t;
            logic [95:0] w[$], wa = 96'h1_0000_0000_0000_0001, wb = 96'h2_0000_0000_0000_0002;
            pair_t p[$], pa, pb;
            rec_t  r[$], ra, rb;
            wide_t x[$], xa, xb;
            int    qq[$][$], qa[$], qb[$];
            int    qd[$][], da[], db[];
            K      k[$], ka, kb;
            initial begin
                pa = '{11, 22}; pb = '{33, 44};
                ra = '{1, "first, long enough to live on the heap"};
                rb = '{2, "second, long enough to live on the heap"};
                foreach (xa.pad[i]) begin xa.pad[i] = i; xb.pad[i] = 7 * i; end
                xa.id = 1; xb.id = 2;
                qa = '{1, 2}; qb = '{3, 4, 5};
                da = '{1, 2}; db = '{3, 4, 5};
                ka = new; kb = new;
                `RUN(w, wa, wb)
                `RUN(p, pa, pb)
                `RUN(r, ra, rb)
                `RUN(x, xa, xb)
                `RUN(qq, qa, qb)
                `RUN(qd, da, db)
                `RUN(k, ka, kb)
                qq[0][0] = 99;
                $display("%0d %0d", qq[0][0], qq[2][0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "ABABBBBBBB\nABABBBBBBB\nABABBBBBBB\nABABBBBBBB\nABABBBBBBB\nABABBBBBBB\nABABBBBBBB\n99 1\n");
}

// foreach iterates 0..size-1 (LRM 12.7.3).
TEST_CASE("queue foreach") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int i, sum;
            initial begin
                q.push_back(4); q.push_back(5); q.push_back(6);
                sum = 0;
                foreach (q[i]) sum = sum + q[i];
                $display("sum=%0d q0=%0d q2=%0d", sum, q[0], q[2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "sum=15 q0=4 q2=6\n");
}

// Assignment is a deep copy: mutating the copy leaves the source untouched
// (value semantics, LRM 7.10).
TEST_CASE("queue assignment is a deep copy") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int r[$];
            initial begin
                q.push_back(4); q.push_back(5); q.push_back(6);
                r = q;
                r[0] = 99;
                r.push_back(7);
                $display("q0=%0d r0=%0d qs=%0d rs=%0d", q[0], r[0], q.size(), r.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "q0=4 r0=99 qs=3 rs=4\n");
}

// q[i] element write updates in place; an out-of-range write is a no-op and an
// out-of-range read yields the element default (LRM 7.10). A 2-state element's
// default is 0 (iverilog's 2-state queue support crashes here, so this is the
// LRM value, not an oracle match; the 4-state x default is oracle-checked below).
TEST_CASE("queue element write and out-of-range default (2-state)") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int r;
            initial begin
                q.push_back(1); q.push_back(2);
                q[1] = 20;
                q[5] = 123;      // out of range: no-op
                r = q[5];        // out of range: default 0
                $display("q0=%0d q1=%0d oob=%0d size=%0d", q[0], q[1], r, q.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "q0=1 q1=20 oob=0 size=2\n");
}

// A 4-state (logic) element powers on / defaults to x: an out-of-range read and
// a pop from an empty queue both yield x (oracle-matched vs iverilog).
TEST_CASE("queue 4-state defaults to x") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] q[$];
            logic [7:0] e;
            initial begin
                $display("oob=%h", q[0]);
                e = q.pop_back();
                $display("popempty=%h", e);
                q.push_back(8'hA5);
                $display("q0=%h oob=%h", q[0], q[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "oob=xx\npopempty=xx\nq0=a5 oob=xx\n");
}

// A pop from an empty 2-state queue returns the element-type default 0 (LRM
// 7.10.2). iverilog returns x here because its `int` queue is internally
// 4-state; Clotho is LRM-correct (docs/LRM_NOTES.md, note 4).
TEST_CASE("queue pop from empty 2-state queue is default 0") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int a;
            initial begin
                a = q.pop_front();
                $display("popempty=%0d size=%0d", a, q.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "popempty=0 size=0\n");
}

// Logical element i of a queue is physical slot (head + i) mod cap, and the
// element access is a compare-and-subtract on that (not a remainder), valid because
// i < len <= cap and head < cap. This walks every shape of it through a ring whose
// head has wrapped: reads and writes at static and dynamic indices, the out-of-
// range index (past the end, negative as an int and as a 64-bit value, huge) that
// must read the default and write nothing, a head that wraps below zero on
// push_front, insert / delete / reverse / sort / pop across the wrap, a queue with
// no capacity at all, and the string and aggregate element lvalues, which index
// the same way. Expected values are the LRM's (7.10, 7.4.5), worked out by hand;
// iverilog has no `%p`, reverse / sort or unpacked structs, so it is not an oracle
// for this one.
TEST_CASE("queue indexing across a wrapped ring") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int a; logic [7:0] b; } rec_t;
            int q[$];
            string sq[$];
            rec_t rq[$];
            int i, k;
            longint li;
            rec_t r;
            initial begin
                // Wrap the head: fill four slots, drop two from the front, add two.
                for (k = 0; k < 4; k++) q.push_back(10 + k);
                void'(q.pop_front());
                void'(q.pop_front());
                q.push_back(14);
                q.push_back(15);
                for (i = 0; i < q.size(); i++) $display("q[%0d]=%0d", i, q[i]);
                for (i = 0; i < q.size(); i++) q[i] = q[i] + 100;
                q[3] = q[3] + 1000;
                $display("%p", q);
                i = 4;  $display("oob %0d", q[i]);
                i = -1; $display("neg %0d", q[i]);
                li = 64'h8000_0000_0000_0003; $display("huge %0d", q[li]);
                i = 4;  q[i] = 99;
                li = -1; q[li] = 98;
                $display("size %0d %p", q.size(), q);
                // The head wraps below zero once the ring has room to wrap into.
                q.push_front(9); q.push_front(8); q.push_front(7); q.push_front(6);
                $display("front %p size %0d", q, q.size());
                for (i = 0; i < q.size(); i++) q[i] = q[i] + 1;
                $display("front+1 %p", q);
                q.insert(2, 500);
                q.delete(5);
                q.reverse();
                $display("rev %p", q);
                q.sort();
                $display("sort %p", q);
                $display("pop %0d %0d", q.pop_back(), q.pop_front());
                // A queue with no ring has no element 0 to read or write.
                q.delete();
                i = 0; $display("empty %0d size %0d", q[i], q.size());
                q[i] = 5; $display("still empty size %0d", q.size());
                for (k = 0; k < 4; k++) sq.push_back($sformatf("s%0d", k));
                void'(sq.pop_front()); void'(sq.pop_front());
                sq.push_back("s4"); sq.push_back("s5");
                for (i = 0; i < sq.size(); i++) begin
                    sq[i] = {sq[i], "!"};
                    $display("sq[%0d]=%s", i, sq[i]);
                end
                i = 4; $display("sq oob '%s'", sq[i]);
                for (k = 0; k < 4; k++) begin r.a = k; r.b = (k * 3) & 8'hFF; rq.push_back(r); end
                r = rq.pop_front(); r = rq.pop_front();
                r.a = 4; r.b = 12; rq.push_back(r);
                r.a = 5; r.b = 15; rq.push_back(r);
                for (i = 0; i < rq.size(); i++) begin
                    rq[i].a = rq[i].a * 10;
                    $display("rq[%0d]=%0d,%0d", i, rq[i].a, rq[i].b);
                end
                i = 4; $display("rq oob %0d", rq[i].a);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "q[0]=12\nq[1]=13\nq[2]=14\nq[3]=15\n"
          "'{112, 113, 114, 1115}\n"
          "oob 0\nneg 0\nhuge 0\n"
          "size 4 '{112, 113, 114, 1115}\n"
          "front '{6, 7, 8, 9, 112, 113, 114, 1115} size 8\n"
          "front+1 '{7, 8, 9, 10, 113, 114, 115, 1116}\n"
          "rev '{1116, 115, 114, 10, 9, 500, 8, 7}\n"
          "sort '{7, 8, 9, 10, 114, 115, 500, 1116}\n"
          "pop 1116 7\n"
          "empty 0 size 0\nstill empty size 0\n"
          "sq[0]=s2!\nsq[1]=s3!\nsq[2]=s4!\nsq[3]=s5!\nsq oob ''\n"
          "rq[0]=20,6\nrq[1]=30,9\nrq[2]=40,12\nrq[3]=50,15\nrq oob 0\n");
}

// The value of a queue is its elements in order (LRM 7.10), whichever end they were added at:
// assigned to another array, blocking or not (7.6, 10.4.2), in a concatenation (10.10), as an
// index (7.8.5) and reordered (7.12.2).
TEST_CASE("operations on a whole queue built from both ends") {
    constexpr std::string_view of_int    = R"(
        module m;
            typedef int elem_t;
            function automatic elem_t name(int i);
                return i;
            endfunction
    )";
    constexpr std::string_view of_string = R"(
        module m;
            typedef string elem_t;
            function automatic elem_t name(int i);
                return $sformatf("element %0d, long enough to live on the heap", i);
            endfunction
    )";
    constexpr std::string_view body      = R"(
            typedef elem_t queue_t[$];
            queue_t q, copy, nba, twice;
            elem_t  d[];
            int     hits[queue_t];
            int     n, found;
            initial begin
                // name(0) .. name(n - 1), the first `front` of them added at the front.
                for (n = 1; n <= 9; n++)
                    for (int front = 0; front <= n; front++) begin
                        q.delete();
                        for (int i = front; i < n; i++) q.push_back(name(i));
                        for (int i = front - 1; i >= 0; i--) q.push_front(name(i));
                        // What the targets held, and how they were built, does not matter.
                        copy.push_front(name(90)); copy.push_front(name(91));
                        nba.push_front(name(92));
                        copy = q;
                        d = q;
                        nba <= q;
                        hits[q]++;
                        #1;
                        if (copy.size() != n || d.size() != n || nba.size() != n) $display("size %0d %0d", n, front);
                        twice = {q, q};
                        if (twice.size() != 2 * n) $display("concat %0d %0d", n, front);
                        foreach (twice[i]) if (twice[i] != name(i % n)) $display("concat %0d %0d", n, front);
                        foreach (q[i])
                            if (copy[i] != name(i) || d[i] != name(i) || nba[i] != name(i))
                                $display("copy %0d %0d", n, front);
                        q.reverse();
                        foreach (q[i]) if (q[i] != name(n - 1 - i)) $display("reverse %0d %0d", n, front);
                        q.shuffle();
                        for (int i = 0; i < n; i++) begin
                            found = 0;
                            foreach (q[j]) if (q[j] == name(i)) found++;
                            if (found != 1) $display("shuffle %0d %0d", n, front);
                        end
                    end
                // One key per length: equal queues are one key.
                $display("%0d keys", hits.num());
            end
        endmodule
    )";
    CHECK(run_capture(std::string(of_int) + std::string(body)) == "9 keys\n");
    CHECK(run_capture(std::string(of_string) + std::string(body)) == "9 keys\n");
}

// LRM 21.2.1.6 prints an element as it would print unformatted, which for a shortreal is its
// value (LRM 6.12: a shortreal is a 32-bit real).
TEST_CASE("%p of a queue and a dynamic array of shortreals") {
    CHECK(run_capture(R"(
        module m;
            shortreal q[$] = '{1.5, -2.25, 0.5};
            shortreal d[] = '{4.0, 8.5};
            initial $display("%p %p", q, d);
        endmodule
    )") == "'{1.5, -2.25, 0.5} '{4, 8.5}\n");
}

// The physical slot of a queue element is head + i less cap when it reaches it,
// not a 64-bit remainder on every element access (and no clamp of a zero
// capacity, since an empty queue has no in-range index). The remainder was a
// `urem i64` in the optimized IR of every queue element select, plain and string.
TEST_CASE("a queue element select has no remainder in its address") {
    const std::string ir = emit_ir(R"(
        module m;
            int q[$];
            string sq[$];
            int i;
            initial begin
                q.push_back(1);
                sq.push_back("a");
                i = $urandom;
                $display("%0d %s", q[i], sq[i]);
                q[i] = 7;
                sq[i] = "b";
            end
        endmodule
    )");
    CHECK(ir.find("urem") == std::string::npos);
    CHECK(ir.find("udiv") == std::string::npos);
}

// A bounded queue `q[$:N]` holds at most N+1 elements (LRM 7.10.1, 7.10.5). A push onto
// a full queue keeps the first N+1 elements: push_back drops the just-pushed
// element, push_front drops the old tail. Oracle-matched vs iverilog.
TEST_CASE("queue bounded push drops excess") {
    constexpr std::string_view src = R"(
        module m;
            int q[$:2];
            string s[$:2];
            int i;
            initial begin
                q.push_back(1); q.push_back(2); q.push_back(3); q.push_back(4);
                $write("pb s=%0d:", q.size());
                foreach (q[i]) $write(" %0d", q[i]);
                $display("");
                q.delete();
                q.push_front(1); q.push_front(2); q.push_front(3); q.push_front(4);
                $write("pf s=%0d:", q.size());
                foreach (q[i]) $write(" %0d", q[i]);
                $display("");
                // The element that is then discarded is still what goes in (LRM 7.10.5).
                s = '{"a", "b", "c"}; s.push_front(s[$]); $display("%p", s);
                s = '{"a", "b", "c"}; s.insert(1, s[2]);  $display("%p", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "pb s=3: 1 2 3\npf s=3: 4 3 2\n"
                              "'{\"c\", \"a\", \"b\"}\n'{\"a\", \"c\", \"b\"}\n");
}

// A queue passed by reference keeps its own bound, wherever it is stored (LRM 7.10.5, 13.5.2).
TEST_CASE("a bounded queue entry of an associative array keeps its bound by reference") {
    constexpr std::string_view src = R"(
        module m;
            typedef int bounded_t [$:2];
            bounded_t map [string];
            task automatic fill(ref bounded_t q);
                for (int i = 0; i < 6; i++) q.push_back(i);
            endtask
            initial begin
                map["x"].push_back(9);
                fill(map["x"]);
                $display("%0d %0d %0d %0d", map["x"].size(), map["x"][0], map["x"][1], map["x"][2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 9 0 1\n");
}

// Building a queue in a loop exercises the ring buffer's growth and the
// scratch-alloca hoisting (the scratch is allocated once, not per iteration).
TEST_CASE("queue built in a loop") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int i, sum;
            initial begin
                for (i = 0; i < 100; i = i + 1) q.push_back(i * 2);
                sum = 0;
                foreach (q[i]) sum = sum + q[i];
                $display("size=%0d first=%0d last=%0d sum=%0d",
                         q.size(), q[0], q[99], sum);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "size=100 first=0 last=198 sum=9900\n");
}

// Queue subroutine ABI (LRM 13.5, 7.10): input copy-in (value semantics),
// output/inout copy-out, and function return. iverilog cannot pass queue
// arguments. The value-semantics rationale (docs/LRM_NOTES.md, note 20) is shared
// with dynamic arrays.
TEST_CASE("queue input argument is copy-in (value semantics)") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int qsum(int a[$]);
                int t = 0;
                foreach (a[i]) t += a[i];
                a.push_back(999);         // mutate the copy
                return t;
            endfunction
            int q[$];
            int s;
            initial begin
                q.push_back(10); q.push_back(20); q.push_back(30);
                s = qsum(q);
                $display("%0d %0d", s, q.size());   // caller unchanged: 60 3
            end
        endmodule
    )";
    CHECK(run_capture(src) == "60 3\n");
}

TEST_CASE("queue output and inout arguments") {
    constexpr std::string_view src = R"(
        module m;
            task automatic fill(output int a[$], input int n);
                for (int i = 0; i < n; i++) a.push_back((i + 1) * 10);
            endtask
            function automatic int bump(inout int a[$]);
                foreach (a[i]) a[i] = a[i] + 1;
                return a.size();
            endfunction
            int q[$];
            int d;
            initial begin
                fill(q, 3);
                $display("%0d %0d %0d %0d", q.size(), q[0], q[1], q[2]);   // 3 10 20 30
                d = bump(q);
                $display("%0d %0d %0d %0d", d, q[0], q[1], q[2]);          // 3 11 21 31
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 10 20 30\n3 11 21 31\n");
}

// The copy-out of an output formal is an assignment to the actual when the task
// returns (LRM 13.5), and the actual here is a place inside another container that
// is resized while the task is suspended. The callee used to be handed the address
// of the place as it was at the call, and wrote its result into storage the
// container had moved away from. No oracle: iverilog 13 parses none of the nested
// forms; the expected values are the assignment `actual = formal` at the return.
TEST_CASE("a container output formal bound to a place inside a resized container") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int tag; int q[$]; } s_t;
            class C;
                int qq[$][$];
            endclass
            int qq[$][$];
            int aq[string][$];
            s_t sq[$];
            int dq[][$];
            int dd[][];
            C   c = new;
            task automatic fill(output int o[$], input int v);
                #2 o = '{v, v + 1, v + 2};
            endtask
            task automatic grow(inout int o[$], input int v);
                #2 o.push_back(v);
            endtask
            task automatic filld(output int o[], input int v);
                #2 o = new[2];
                o[0] = v;
                o[1] = v + 1;
            endtask
            initial begin
                s_t s;
                s.tag = 0;
                s.q   = '{1};
                qq.push_back('{1});
                aq["k"] = '{1};
                sq.push_back(s);
                dq = new[1];
                dd = new[1];
                c.qq.push_back('{1});
                c.qq.push_back('{2});
                fork
                    fill(qq[0], 10);
                    fill(aq["k"], 20);
                    fill(sq[0].q, 30);
                    fill(dq[0], 40);
                    fill(c.qq[0], 50);
                    grow(c.qq[1], 60);
                    filld(dd[0], 70);
                    begin
                        #1;
                        for (int i = 0; i < 2000; i++) begin
                            qq.push_back('{i});
                            aq[$sformatf("n%0d", i)] = '{i};
                            s.tag = i;
                            sq.push_back(s);
                            c.qq.push_back('{i});
                        end
                        dq = new[2000](dq);
                        dd = new[2000](dd);
                    end
                join
                $display("%p %p %p %p", qq[0], aq["k"], sq[0].q, dq[0]);
                $display("%p %p %p", c.qq[0], c.qq[1], dd[0]);
                $display("%0d %0d %0d %0d", qq.size(), aq.num(), sq.size(), c.qq.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "'{10, 11, 12} '{20, 21, 22} '{30, 31, 32} '{40, 41, 42}\n"
                              "'{50, 51, 52} '{2, 60} '{70, 71}\n"
                              "2001 2001 2001 2002\n");
}

// A queue formal bound to a dynamic array and the reverse: the copy-in and the
// copy-out are assignments between the two kinds (LRM 13.5 over 7.5.1 and 7.10.2).
// The callee used to be handed the actual's handle as if it were one of its own
// kind, and the actual came back empty or with a stray element. iverilog 13 asserts
// on the call, so the LRM is the oracle.
TEST_CASE("a queue output formal bound to a dynamic array, and the reverse") {
    constexpr std::string_view src = R"(
        module m;
            int d[];
            int q[$];
            task automatic fq(output int o[$]);
                o = '{1, 2, 3};
            endtask
            task automatic fd(output int o[]);
                o = new[3];
                o[0] = 5; o[1] = 6; o[2] = 7;
            endtask
            task automatic incq(inout int o[$]);
                foreach (o[i]) o[i] += 100;
                o.push_back(9);
            endtask
            function automatic int incd(inout int o[]);
                foreach (o[i]) o[i] += 1000;
                return o.size();
            endfunction
            initial begin
                int n;
                fq(d);
                fd(q);
                $display("%p %p", d, q);
                incq(d);
                n = incd(q);
                $display("%p %p %0d", d, q, n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "'{1, 2, 3} '{5, 6, 7}\n'{101, 102, 103, 9} '{1005, 1006, 1007} 3\n");
}

// The copy-in of an input formal is the same assignment in the other direction: the
// callee gets a container of its formal's kind holding the actual's elements, and
// the actual is not written. This was refused with "unsupported assignment target".
TEST_CASE("a queue input formal bound to a dynamic array, and the reverse") {
    constexpr std::string_view src = R"(
        module m;
            int d[];
            int q[$];
            function automatic int sumq(input int o[$]);
                sumq = 0;
                o.push_back(100);
                foreach (o[i]) sumq += o[i];
                sumq = sumq * 10 + o.size();
            endfunction
            function automatic int sumd(input int o[]);
                sumd = 0;
                foreach (o[i]) sumd += o[i];
                o[0] = 0;
                sumd = sumd * 10 + o.size();
            endfunction
            initial begin
                d = new[3];
                d[0] = 1; d[1] = 2; d[2] = 3;
                q = '{4, 5};
                $display("%0d %0d", sumq(d), sumd(q));
                $display("%p %p", d, q);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1064 92\n'{1, 2, 3} '{4, 5}\n");
}

// A fixed-size array bound to a dynamic array or queue formal copies in as the
// assignment `formal = actual` (LRM 13.5 over 7.5.1 and 7.10.2), which has no size to
// check; a fixed-size output formal bound to a dynamic array or queue assigns the
// actual from it, which gives the actual the formal's size. Slices, struct elements
// and an actual that is a frame local are the shapes that take other paths. iverilog
// 13 asserts on these calls, so the LRM is the oracle.
TEST_CASE("a fixed-size array bound to a container input formal, and a fixed-size output formal bound to one") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int a; int b; } pair_t;
            int f[3];
            int d[];
            int q[$];
            pair_t ps[2];
            function automatic int sumq(input int o[$]);
                sumq = 0;
                o.push_back(100);
                foreach (o[i]) sumq += o[i];
                sumq = sumq * 10 + o.size();
            endfunction
            function automatic int sumd(input int o[]);
                sumd = 0;
                foreach (o[i]) sumd += o[i];
                o[0] = 0;
                sumd = sumd * 10 + o.size();
            endfunction
            function automatic int firstb(input pair_t o[$]); return o[0].b * 10 + o.size(); endfunction
            task automatic fill3(output int o[3]); o = '{7, 8, 9}; endtask
            task automatic fillp(output pair_t o[2]); o[0].a = 1; o[0].b = 2; o[1].a = 3; o[1].b = 4; endtask
            task automatic local_test();
                int lf[3];
                int ld[];
                lf = '{1, 1, 1};
                $display("%0d", sumq(lf));
                fill3(ld);
                $display("%p", ld);
            endtask
            initial begin
                int a[4:2];
                f = '{1, 2, 3};
                a = '{4, 5, 6};
                q = '{9};
                $display("%0d %0d %0d %0d", sumq(f), sumd(f), sumq(a), sumd(a));
                $display("%p %p", f, a);
                ps = '{'{5, 6}, '{7, 8}};
                $display("%0d", firstb(ps));
                fill3(d);
                fill3(q);
                $display("%p %p", d, q);
                fillp(ps);
                $display("%p", ps);
                local_test();
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1064 63 1154 153\n'{1, 2, 3} '{4, 5, 6}\n62\n'{7, 8, 9} '{7, 8, 9}\n"
                              "'{'{a:1, b:2}, '{a:3, b:4}}\n1034\n'{7, 8, 9}\n");
}

// The other directions copy into the fixed-size side, and LRM 7.6 compares the sizes at
// run time, which Clotho does not lower (the statement `f = d;` is refused as well).
// Each used to write a handle's words over the fixed array, crash the compiler, or be
// refused with a message about a conversion.
TEST_CASE(
  "a dynamic array or queue bound to a fixed-size formal, and a fixed-size array to a container output, is refused") {
    constexpr std::string_view head = R"(
        module m;
            int f[3];
            int d[];
            int q[$];
            int n;
            function automatic int sum3(input int o[3]); return o[0] + o[1] + o[2]; endfunction
            task automatic fq(output int o[$]); o = '{1, 2, 3}; endtask
            task automatic fd(inout int o[]); o = new[3]; endtask
            task automatic bump3(inout int o[3]); o[0] += 1; endtask
    )";
    for (const std::string_view call :
         { "fq(f);", "fd(f);", "n = sum3(d);", "n = sum3(q);", "bump3(d);", "bump3(q);" }) {
        CAPTURE(call);
        const LowerResult r =
          lower_text(std::string(head) + "initial begin " + std::string(call) + " end\nendmodule\n");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("binding a dynamic array or queue to a fixed-size array formal") !=
                        std::string::npos,
                      r.diagnostic_text());
    }
}

TEST_CASE("queue function return value") {
    constexpr std::string_view src = R"(
        module m;
            typedef int iq[$];
            function automatic iq mk(int n);
                iq t;
                for (int i = 0; i < n; i++) t.push_back(i * i);
                return t;
            endfunction
            int q[$];
            initial begin
                q = mk(4);
                $display("%0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4 0 1 4 9\n");
}

// A queue as a function-frame local (per-call handle slot, freed at exit).
TEST_CASE("queue as a function local") {
    constexpr std::string_view src = R"(
        module m;
            function automatic int f(int n);
                int t[$];
                for (int i = 0; i < n; i++) t.push_back(i + 1);
                return t.size() + t[0] + t[n - 1];
            endfunction
            initial $display("%0d %0d", f(4), f(2));
        endmodule
    )";
    CHECK(run_capture(src) == "9 5\n");
}

// $size(q) on a runtime queue lowers to .size() (LRM 20.7).
TEST_CASE("queue $size") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            initial begin
                q.push_back(1); q.push_back(2); q.push_back(3);
                $display("%0d", $size(q));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3\n");
}

// -- Composition: heap-handle leaves inside aggregates (recursive lifecycle) --
//
// Queue / dynamic-array members of unpacked structs and class bodies, and
// fixed arrays of queues, ride the recursive aggregate storage model: real
// handle slots, power-on empty, per-leaf deep copy, teardown walks. iverilog
// has no struct/queue composition support at all.

TEST_CASE("queue struct member: push/size/index and whole-struct deep copy") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int q[$]; int x; } sq_t;
            sq_t a, b;
            initial begin
                a.x = 5; a.q.push_back(42); a.q.push_back(7);
                b = a;
                a.q.push_back(99); a.x = 1;
                $display("a: x=%0d n=%0d %0d %0d %0d", a.x, a.q.size(), a.q[0], a.q[1], a.q[2]);
                $display("b: x=%0d n=%0d %0d %0d", b.x, b.q.size(), b.q[0], b.q[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a: x=1 n=3 42 7 99\nb: x=5 n=2 42 7\n");
}

TEST_CASE("dynamic-array struct member: new/write and whole-struct deep copy") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int d[]; int x; } sd_t;
            sd_t a, b;
            initial begin
                a.x = 3; a.d = new[2]; a.d[0] = 7; a.d[1] = 8;
                b = a;
                a.d[0] = 100;
                $display("a: %0d %0d %0d %0d", a.x, a.d.size(), a.d[0], a.d[1]);
                $display("b: %0d %0d %0d %0d", b.x, b.d.size(), b.d[0], b.d[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a: 3 2 100 8\nb: 3 2 7 8\n");
}

TEST_CASE("queue class property") {
    constexpr std::string_view src = R"(
        module m;
            class C; int q[$]; int x; endclass
            C c;
            initial begin
                c = new; c.x = 1; c.q.push_back(2); c.q.push_back(3);
                $display("%0d %0d %0d %0d", c.x, c.q.size(), c.q[0], c.q.pop_back());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 2 2 3\n");
}

TEST_CASE("fixed array of queues: per-cell independence and whole-array copy") {
    constexpr std::string_view src = R"(
        module m;
            int q[3][$];
            int a[2][$], b[2][$];
            initial begin
                q[0].push_back(10); q[2].push_back(30); q[2].push_back(31);
                $display("%0d %0d %0d %0d %0d", q[0].size(), q[1].size(), q[2].size(),
                         q[0][0], q[2][1]);
                a[0].push_back(1); a[1].push_back(2); a[1].push_back(3);
                b = a;
                a[1].push_back(4);
                $display("%0d %0d %0d %0d", b[0].size(), b[1].size(), b[1][1], a[1].size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 0 2 10 31\n1 2 3 3\n");
}

TEST_CASE("nested struct with queue and string leaves deep-copies per leaf") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int q[$]; string s; } in_t;
            typedef struct { in_t inner; int y; } out_t;
            out_t a, b;
            initial begin
                a.y = 9; a.inner.s = "hi"; a.inner.q.push_back(5);
                b = a;
                a.inner.q.push_back(6); a.inner.s = "bye";
                $display("a: %0d %s %0d", a.y, a.inner.s, a.inner.q.size());
                $display("b: %0d %s %0d %0d", b.y, b.inner.s, b.inner.q.size(), b.inner.q[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a: 9 bye 2\nb: 9 hi 1 5\n");
}

TEST_CASE("frame-local struct with queue and string members: per-call lifecycle") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int q[$]; string s; } t;
            function automatic int f(int i);
                t v;
                v.q.push_back(i); v.s = "x";
                return v.q[0] + v.q.size();
            endfunction
            initial begin
                int acc;
                for (int i = 0; i < 100; i++) acc += f(i);
                $display("acc=%0d", acc);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "acc=5050\n");
}

TEST_CASE("NBA to a scalar member coexists with a queue member") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int q[$]; logic [7:0] v; } t;
            t s;
            logic clk = 0;
            always @(posedge clk) s.v <= 8'hAB;
            initial begin
                s.q.push_back(3);
                #1 clk = 1;
                #1 $display("%h %0d", s.v, s.q[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "ab 3\n");
}

TEST_CASE("foreach over a struct-member queue") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int q[$]; } t;
            t s;
            initial begin
                int acc;
                s.q.push_back(1); s.q.push_back(2); s.q.push_back(3);
                foreach (s.q[i]) acc += s.q[i];
                $display("acc=%0d", acc);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "acc=6\n");
}

// -- String elements (rt_elem_ops managed lifecycle) --
//
// `string q[$]` / `string d[]`: elements are rt_string handles constructed,
// deep-copied, and destroyed through the per-element descriptor. iverilog has no
// string-element container support.

TEST_CASE("string queue: push/pop/index/element methods/OOB default") {
    constexpr std::string_view src = R"(
        module m;
            string q[$];
            initial begin
                q.push_back("hello");
                q.push_back("world");
                q.push_front("first");
                $display("%0d %s %s %s", q.size(), q[0], q[1], q[2]);
                $display("pop=%s pop=%s n=%0d", q.pop_front(), q.pop_back(), q.size());
                q[0] = "changed";
                $display("%s len=%0d oob=[%s]", q[0], q[0].len(), q[5]);
                q.delete(0);
                $display("after del n=%0d", q.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "3 first hello world\npop=first pop=world n=1\nchanged len=7 oob=[]\n"
          "after del n=0\n");
}

TEST_CASE("string queue deep copy is per-element") {
    constexpr std::string_view src = R"(
        module m;
            string q[$], q2[$];
            initial begin
                q.push_back("keep");
                q2 = q;
                q[0] = "zzz";
                $display("copy=%s orig=%s", q2[0], q[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "copy=keep orig=zzz\n");
}

TEST_CASE("string dynamic array: new/element write/concat from element") {
    constexpr std::string_view src = R"(
        module m;
            string d[];
            initial begin
                d = new[2];
                d[0] = "dyn0"; d[1] = {d[0], "+"};
                $display("%s %s %0d", d[0], d[1], d.size());
                d = new[1](d);
                $display("%s %0d", d[0], d.size());
                d.delete();
                $display("%0d", d.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "dyn0 dyn0+ 2\ndyn0 1\n0\n");
}

TEST_CASE("struct member queue of strings deep-copies; frame-local lifecycle") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { string q[$]; int x; } t;
            t a, b;
            function automatic string f(string base);
                string lq[$];
                lq.push_back({base, "!"});
                return lq.pop_front();
            endfunction
            initial begin
                a.x = 1; a.q.push_back("aa"); a.q.push_back("bb");
                b = a;
                a.q[0] = "mut";
                $display("%0d %s %s | %s", b.x, b.q[0], b.q[1], a.q[0]);
                $display("%s", f("hi"));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 aa bb | mut\nhi!\n");
}

// Assignment-pattern source `q = '{...}` builds the queue element-wise (LRM
// 7.10). Verified against verilator (iverilog crashes on queues).
TEST_CASE("queue assignment from an assignment pattern") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            initial begin
                q = '{10, 20, 30, 40};
                $display("s=%0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "s=4 10 20 30 40\n");
}

// Concatenation source `q = {a, e, b}` splices whole-queue operands and single
// elements; a self-referential `q = {q, e}` is alias-safe (temp materialized
// before the deep copy back). Verified against verilator.
TEST_CASE("queue assignment from a concatenation") {
    constexpr std::string_view src = R"(
        module m;
            int q[$], r[$];
            initial begin
                q = '{1, 2, 3};
                r = {5, q, 6, q};
                $display("r s=%0d %0d %0d %0d %0d %0d %0d %0d %0d",
                         r.size(), r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
                q = {q, 4};
                $display("self s=%0d last=%0d", q.size(), q[$]);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "r s=8 5 1 2 3 6 1 2 3\n"
          "self s=4 last=4\n");
}

// `q = f` (LRM 7.10.2): a queue can be assigned from a fixed-size unpacked
// array too, not just another queue or a dynamic array. No direct runtime
// path exists for this shape (rt_queue_append_range only walks an rt_queue
// source, and a fixed array has no handle at all -- just flat storage), so
// it stages through a temp dynamic array (the same fill a dynamic-array
// TARGET uses) and reuses queue_copy_dynarr. Previously this silently
// misread the fixed array's flat bytes as an rt_queue{base,head,len,cap}
// handle instead of refusing or working -- a genuine data-corrupting bug, not
// merely an unsupported construct. No oracle: iverilog crashes an internal
// assertion compiling ANY queue in this file's shape. Hand-checked against
// the LRM.
TEST_CASE("queue assignment from a fixed-size array") {
    constexpr std::string_view src = R"(
        module m;
            int f[5];
            int q[$];
            initial begin
                f = '{1, 2, 3, 4, 5};
                q = f;
                $display("s=%0d %0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3], q[4]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "s=5 1 2 3 4 5\n");
}

// The declaration-initializer form (`int q[$] = f;` / `int q[$] = d;`) shares
// emit_handle_member_copy with every other handle-typed member initializer
// and had the identical bug independently: a fixed-array source produced a
// silently WRONG result (garbage bytes happened to decode as an empty queue
// rather than crashing), and a dynamic-array source was a genuine crash.
TEST_CASE("queue declaration initializer from a fixed-size array or a dynamic array") {
    constexpr std::string_view src = R"(
        module m;
            int f[3] = '{1, 2, 3};
            int q[$] = f;
            int d[] = '{4, 5, 6, 7};
            int qd[$] = d;
            initial begin
                $display("fixed s=%0d %0d %0d", q.size(), q[0], q[2]);
                $display("dynarr s=%0d %0d %0d", qd.size(), qd[0], qd[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "fixed s=3 1 3\n"
                              "dynarr s=4 4 7\n");
}

// A queue slice `q[a:b]` (LRM 7.10.1) yields a new queue. Bounds clamp to
// [0, size-1]; a>b is empty. A self-slice `q = q[a:b]` is alias-safe. Verified
// against verilator.
TEST_CASE("queue slice") {
    constexpr std::string_view src = R"(
        module m;
            int q[$], s[$];
            initial begin
                q = '{10, 20, 30, 40, 50};
                s = q[1:3];
                $display("mid s=%0d %0d %0d %0d", s.size(), s[0], s[1], s[2]);
                s = q[-2:1];
                $display("loclamp s=%0d %0d %0d", s.size(), s[0], s[1]);
                s = q[3:100];
                $display("hiclamp s=%0d %0d %0d", s.size(), s[0], s[1]);
                s = q[3:1];
                $display("empty s=%0d", s.size());
                q = q[1:3];
                $display("self s=%0d %0d %0d %0d", q.size(), q[0], q[1], q[2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "mid s=3 20 30 40\n"
          "loclamp s=2 10 20\n"
          "hiclamp s=2 40 50\n"
          "empty s=0\n"
          "self s=3 20 30 40\n");
}

// `$` in a queue range-select bound (LRM 7.10.4) is the queue's runtime
// size() - 1, not a fixed/packed array's declared high bound: `q = q[1:$]`
// == `q.delete(0)`, `q = q[0:$-1]` drops the tail, `q[$:$]` is the last
// element alone, and arithmetic on it (`$-1`) is ordinary int math. `q = {}`
// (an empty concatenation) clears a queue exactly like `q.delete()` (7.10.2).
// No iverilog oracle: it rejects `$` in a queue range-select as a syntax
// error outright. Hand-checked against the LRM.
TEST_CASE("queue $ slice bound and empty-literal clear") {
    constexpr std::string_view src = R"(
        module m;
            int q[$], s[$];
            initial begin
                q = '{1, 2, 3, 4, 5};
                q = {};
                $display("clear s=%0d", q.size());

                q = '{1, 2, 3, 4, 5};
                q = q[1:$];
                $display("popfront s=%0d %0d", q.size(), q[0]);

                q = '{1, 2, 3, 4, 5};
                q = q[0:$-1];
                $display("popback s=%0d %0d", q.size(), q[q.size()-1]);

                q = '{7, 8, 9};
                s = q[$:$];
                $display("lastonly s=%0d %0d", s.size(), s[0]);

                q = '{1, 2, 3, 4, 5, 6};
                q = q[1:$-1];
                $display("middle s=%0d %0d %0d", q.size(), q[0], q[q.size()-1]);

                q = {};
                s = q[1:$];
                $display("emptysrc s=%0d", s.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "clear s=0\n"
          "popfront s=4 2\n"
          "popback s=4 4\n"
          "lastonly s=1 9\n"
          "middle s=4 2 5\n"
          "emptysrc s=0\n");
}

// Indexed part-select `q[i +: n]` / `q[i -: n]` (LRM 7.4.5 and 7.4.6 give a
// slice `A[i+:c]` a constant width `c`; 7.10.1 lets a queue slice's bounds be
// non-constant). Unlike a fixed/packed array, a queue's width `n` need
// not be a compile-time constant. Both bounds clamp against the queue's
// actual length exactly like the `a:b` form (`queue slice`, above), and the
// base index may itself spell `$` (the last valid index). No iverilog
// oracle: it crashes (an internal assertion) compiling ANY indexed
// part-select of a queue, constant width included. Hand-checked against the
// LRM.
TEST_CASE("queue indexed part-select slice") {
    constexpr std::string_view src = R"(
        module m;
            int q[$], s[$];
            int n, i;
            initial begin
                q = '{1, 2, 3, 4, 5, 6, 7, 8};
                s = q[2 +: 3];
                $display("up-const s=%0d %0d %0d %0d", s.size(), s[0], s[1], s[2]);
                s = q[5 -: 3];
                $display("down-const s=%0d %0d %0d %0d", s.size(), s[0], s[1], s[2]);
                n = 3;
                s = q[2 +: n];
                $display("up-runtime-n s=%0d %0d %0d %0d", s.size(), s[0], s[1], s[2]);
                i = 4;
                s = q[i +: 2];
                $display("up-runtime-i s=%0d %0d", s.size(), s[0]);
                s = q[$ -: 3];
                $display("down-from-end s=%0d %0d %0d %0d", s.size(), s[0], s[1], s[2]);
                s = q[6 +: 5];
                $display("up-oob s=%0d %0d", s.size(), s[0]);
                s = q[1 -: 5];
                $display("down-oob s=%0d %0d", s.size(), s[0]);
                s = q[100 +: 3];
                $display("fully-oob s=%0d", s.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "up-const s=3 3 4 5\n"
          "down-const s=3 4 5 6\n"
          "up-runtime-n s=3 3 4 5\n"
          "up-runtime-i s=2 5\n"
          "down-from-end s=3 6 7 8\n"
          "up-oob s=2 7\n"
          "down-oob s=2 1\n"
          "fully-oob s=0\n");
}

// A bounded queue built from a too-long concatenation keeps the first N+1
// elements (LRM 10.10, 7.10.5). No verilator oracle (it miscompiles bounded-queue
// concat); hand-checked against the LRM.
TEST_CASE("queue slice/concat into a bounded queue drops the tail") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int b3[$:3];
            initial begin
                q = '{1, 2, 3, 4, 5};
                b3 = {q, q};
                $display("s=%0d %0d %0d %0d %0d", b3.size(), b3[0], b3[1], b3[2], b3[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "s=4 1 2 3 4\n");
}

// %p (LRM 21.2.1.6) renders '{e0, e1, ...} over the runtime element count:
// integral leaves as minimal decimal (the clause's "as [it] would unformatted",
// with 21.2.1.3's x/z collapse), reals as %g, strings quoted, empty as '{}.
// Nested-in-struct reuses the same runtime path.
TEST_CASE("%p of a queue") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            string sq[$];
            logic [7:0] lq[$];
            int e[$];
            typedef struct { int a; int q[$]; } t;
            t s;
            initial begin
                q = '{10, 20, 30};
                $display("%p", q);
                sq = '{"ab", "cd"};
                $display("%p", sq);
                lq.push_back(8'hA); lq.push_back(8'hz5); lq.push_back(8'hFF);
                $display("%p", lq);
                $display("%p", e);
                s.a = 1; s.q.push_back(4); s.q.push_back(5);
                $display("%p", s);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "'{10, 20, 30}\n"
          "'{\"ab\", \"cd\"}\n"
          "'{10, Z, 255}\n"
          "'{}\n"
          "'{a:1, q:'{4, 5}}\n");
}

// Whole-queue == / != (LRM 11.2.2, 11.4.5): different sizes are a definite 0;
// same size folds a per-element compare with x-propagation for 4-state elements
// (any definite mismatch -> 0, else x if any unknown, else 1). Verified against
// verilator on 2-state/string; the 4-state x cases hand-derive to 11.4.5, the
// same rule as for a packed vector (docs/LRM_NOTES.md, note 13).
TEST_CASE("queue equality with x-propagation") {
    constexpr std::string_view src = R"(
        module m;
            int a[$], b[$];
            logic [7:0] la[$], lb[$];
            string sa[$], sb[$];
            initial begin
                a = '{1,2,3}; b = '{1,2,3};
                $display("%b%b", (a==b), (a!=b));
                b = '{1,2,4}; $display("%b", (a==b));
                b = '{1,2};   $display("%b", (a==b));
                la = '{8'h1, 8'h2}; lb = '{8'h1, 8'hxx};
                $display("%b", (la==lb));
                la = '{8'h1, 8'h9}; lb = '{8'h1, 8'hx3};
                $display("%b", (la==lb));
                sa = '{"hi","yo"}; sb = '{"hi","yo"}; $display("%b", (sa==sb));
                sb = '{"hi","no"}; $display("%b", (sa==sb));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "10\n0\n0\nx\n0\n1\n0\n");
}

// === / !== over a queue used to reach a generic scalar-Load lowering
// instead of the aggregate-equality reduction above (the frontend only
// special-cased Equality/Inequality): the backend's defense-in-depth check
// caught the resulting bad IR shape and aborted with an unlocated "plane
// load of a container handle". Found via UVM's `uvm_field_queue_string`
// field-automation macro, whose generated body compares a `string q[$]`
// field with `===`. A string leaf never carries x/z (LRM 6.16.9), so the
// X-propagating == walk is exact for === here too.
TEST_CASE("queue case-equality with a string element (LRM 11.2.2, 11.4.5)") {
    CHECK(run_capture(R"(
        module m;
            string q1[$], q2[$];
            initial begin
                q1.push_back("a"); q1.push_back("b");
                q2.push_back("a"); q2.push_back("b");
                $display("ceq=%b cne=%b", q1 === q2, q1 !== q2);
                q2[1] = "c";
                $display("ceq=%b cne=%b", q1 === q2, q1 !== q2);
            end
        endmodule
    )") == "ceq=1 cne=0\nceq=0 cne=1\n");
}

// == of an unpacked struct with a queue member walks the member element-wise
// (the AggEq element walk). Verified against verilator.
TEST_CASE("struct-with-queue-member equality") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int x; int q[$]; } t;
            t s1, s2;
            initial begin
                s1.x = 1; s1.q = '{5,6};
                s2.x = 1; s2.q = '{5,6};
                $display("%b", (s1==s2));
                s2.q = '{5,7};
                $display("%b", (s1==s2));
                s2.q = '{5,6}; s2.x = 2;
                $display("%b", (s1==s2));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1\n0\n0\n");
}

// Whole-queue nonblocking assignment `q <= rhs` (LRM 10.4.2): the RHS is
// deep-copied in the Active region and moved into the target in the NBA region,
// so the update is not visible until after the current region. A later blocking
// write is overwritten by the NBA commit (last write wins). Verified against
// verilator on 2-state; string-element move exercises the managed-deinit path.
TEST_CASE("nonblocking whole-queue assignment") {
    constexpr std::string_view src = R"(
        module m;
            int q[$], r[$];
            initial begin
                q = '{1, 2, 3};
                r <= q;
                $display("imm=%0d", r.size());
                #1;
                $display("post=%0d %0d %0d %0d", r.size(), r[0], r[1], r[2]);
                q = '{9, 8};
                q <= '{5, 5, 5};
                q.push_back(7);
                $display("qimm=%0d", q.size());
                #1;
                $display("qpost=%0d %0d", q.size(), q[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "imm=0\n"
          "post=3 1 2 3\n"
          "qimm=3\n"
          "qpost=3 5\n");
}

// A clocked queue register `q <= d` reads the sampled d each posedge (LRM
// 10.4.2). Verified byte-identical to verilator; string elements move-commit
// cleanly (the NBA move frees the target's prior strings).
TEST_CASE("nonblocking whole-queue register and managed elements") {
    constexpr std::string_view src = R"(
        module m;
            logic clk = 0;
            int q[$], d[$];
            string s[$], t[$];
            always #5 clk = ~clk;
            initial begin
                d = '{10};
                @(posedge clk); #1;
                $display("c1 %0d %0d", q.size(), q[0]);
                d = '{20, 30};
                @(posedge clk); #1;
                $display("c2 %0d %0d %0d", q.size(), q[0], q[1]);
                t = '{"x", "y", "z"};
                s = '{"aa", "bb"};
                t <= s;
                #1;
                $display("t %0d %s %s", t.size(), t[0], t[1]);
                $finish;
            end
            always @(posedge clk) q <= d;
        endmodule
    )";
    CHECK(run_capture(src) ==
          "c1 1 10\n"
          "c2 2 20 30\n"
          "t 2 aa bb\n");
}

// -- Class-handle elements (LRM 7.10 with 8.3) ---------------------------------
//
// A handle element needs no lifecycle: the value IS the 64-bit handle, objects are
// never freed (docs/design/classes.md), copying a queue copies handles (not
// objects), and `==` on two handles is identity. So the POD element path carries it
// as-is -- only the element-type gate had to admit it.

TEST_CASE("queue of class handles: push, index, and reference semantics") {
    constexpr std::string_view src = R"(
        class Item;
            int v;
            function new(int v_);
                v = v_;
            endfunction
        endclass
        module m;
            Item q[$];
            Item a, b;
            initial begin
                a = new(7);
                b = new(9);
                q.push_back(a);
                q.push_back(b);
                q.push_front(a);
                $display("n=%0d %0d %0d %0d", q.size(), q[0].v, q[1].v, q[2].v);
                // The queue holds handles, so mutating through the element is
                // visible through the original variable.
                q[1].v = 70;
                $display("a=%0d", a.v);
                // Identity, not value: q[0] and q[1] are the same object.
                $display("same=%0b other=%0b", q[0] == q[1], q[0] == q[2]);
                q.delete(0);
                $display("after n=%0d %0d", q.size(), q[0].v);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=3 7 7 9\n"
                              "a=70\n"
                              "same=1 other=0\n"
                              "after n=2 70\n");
}

TEST_CASE("queue of class handles: null default, whole-queue copy, foreach") {
    constexpr std::string_view src = R"(
        class Item;
            int v;
        endclass
        module m;
            Item q[$], c[$];
            Item x;
            int  sum;
            initial begin
                // An out-of-range read yields the element default, which for a
                // handle is null (LRM Table 7-1).
                x = q[0];
                $display("empty null=%0b", x == null);
                for (int i = 0; i < 3; i++) begin
                    // `automatic` is load-bearing: a block declaration defaults to
                    // STATIC lifetime, whose initializer runs once before time zero
                    // (LRM 6.21), so a static `it` would be ONE object pushed three
                    // times and every element would read back the same v.
                    automatic Item it = new;
                    it.v = i + 1;
                    q.push_back(it);
                end
                // A whole-queue copy is a value copy of the HANDLES: the copy is
                // independent as a container, but shares the objects.
                c = q;
                c.push_back(null);
                q[0].v = 100;
                foreach (c[i]) begin
                    if (c[i] != null) sum += c[i].v;
                end
                $display("q=%0d c=%0d sum=%0d", q.size(), c.size(), sum);
                $display("tail null=%0b", c[$] == null);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "empty null=1\n"
                              "q=3 c=4 sum=105\n"
                              "tail null=1\n");
}

TEST_CASE("dynamic array of class handles") {
    constexpr std::string_view src = R"(
        class Item;
            int v;
        endclass
        module m;
            Item d[];
            initial begin
                d = new[2];
                $display("null0=%0b", d[0] == null);
                d[0] = new;
                d[0].v = 5;
                d[1] = d[0];
                d[1].v = 6;
                $display("n=%0d v=%0d", d.size(), d[0].v);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "null0=1\n"
                              "n=2 v=6\n");
}

// `%p` over a container of class handles. Each element renders as `null` or its class
// name -- the same rule a handle follows at any other depth, which is what keeps it
// cycle-safe. The element cannot go through the flat runtime descriptor (a handle is
// a 64-bit word, so it would print the pointer), so a class element routes the
// container through the loop render instead, like every other element the descriptor
// cannot describe. Verilator 5.050 prints `'{t::Item}` here, the same shape.
TEST_CASE("%p of a container of class handles prints the class name per element") {
    CHECK(run_capture(R"(
        class Item;
            int v;
        endclass
        module m;
            Item q[$];
            Item d[];
            Item a[2];
            initial begin
                Item it = new;
                q.push_back(it);
                q.push_back(null);
                d = new[2];
                d[1] = new;
                a[0] = new;
                $display("q=%p d=%p a=%p", q, d, a);
                q.delete();
                $display("empty=%p", q);
            end
        endmodule
    )") == "q='{Item, null} d='{null, Item} a='{Item, null}\nempty='{}\n");
}

TEST_CASE("pushing an event copies the reference to it") {
    // An event element is a 64-bit handle like a class handle, with one difference
    // the descriptor carries: rt_elem_event CONSTRUCTS a new object per slot
    // (LRM Table 6-7's "New event"), where every other kind copies a constant
    // prototype. Copying an element copies the handle, so both slots then name one
    // object -- LRM 15.5.5's merge.
    CHECK(run_capture(R"(
        module m;
            event q[$];
            event a;
            int n = 0;
            initial begin
                q.push_back(a);
                q.push_back(a);
                fork forever begin @(q[0]); n++; end join_none
                #1 -> a;
                #1 $display("n=%0d same=%0b size=%0d", n, q[0] == q[1], q.size());
            end
        endmodule
    )") == "n=1 same=1 size=2\n");
}

// -- Aggregate elements (LRM 7.10 with 7.2) ------------------------------------

// -- chandle elements (LRM 7.10 with 6.14) -------------------------------------
//
// A chandle element needs no lifecycle either: the value IS the opaque 64-bit
// word (LRM 6.14), so it rides the exact same POD element path a class handle
// does -- guard_container_element (src/lower/Types.cpp) admits the two for the same
// reason. SystemVerilog offers no way to MAKE a non-null chandle without DPI, so
// libc malloc/free stand in as the no-.so probe the rest of the chandle test
// suite already uses (display_test.cpp, dpi_test.cpp).

TEST_CASE("queue of chandles: push, index, and identity") {
    constexpr std::string_view src = R"(
        module m;
            import "DPI-C" function chandle malloc(input longint size);
            import "DPI-C" function void    free(input chandle p);
            chandle q[$];
            chandle a, b;
            initial begin
                a = malloc(8);
                b = malloc(8);
                q.push_back(a);
                q.push_back(b);
                q.push_front(a);
                $display("n=%0d", q.size());
                // Identity, not value: q[0] and q[1] are the SAME chandle (both a);
                // q[1] and q[2] differ (a vs b).
                $display("same=%0b other=%0b", q[0] == q[1], q[1] == q[2]);
                q.delete(0);
                $display("after n=%0d head=%0b", q.size(), q[0] == a);
                free(a);
                free(b);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=3\n"
                              "same=1 other=0\n"
                              "after n=2 head=1\n");
}

TEST_CASE("queue of chandles: null default and whole-queue copy independence") {
    constexpr std::string_view src = R"(
        module m;
            import "DPI-C" function chandle malloc(input longint size);
            import "DPI-C" function void    free(input chandle p);
            chandle q[$], c[$];
            chandle x, h1, h2;
            initial begin
                // An out-of-range read yields the element default, which for a
                // handle is null (LRM Table 7-1).
                x = q[0];
                $display("empty null=%0b", x == null);
                h1 = malloc(8);
                h2 = malloc(8);
                q.push_back(h1);
                q.push_back(h2);
                // A whole-queue copy is a value copy of the HANDLES: the copy is
                // independent as a container (pushing to `c` does not touch `q`)
                // but shares the chandle identities it already held.
                c = q;
                c.push_back(null);
                $display("q=%0d c=%0d", q.size(), c.size());
                $display("shared=%0b tail null=%0b", c[0] == q[0], c[$] == null);
                free(h1);
                free(h2);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "empty null=1\n"
                              "q=2 c=3\n"
                              "shared=1 tail null=1\n");
}

//
// The element slot holds the recursive storage image, so `q[i]` is a heap-anchored
// aggregate lvalue: member and element selects descend it with the ordinary
// aggregate machinery, and a whole element crosses the rt_queue_* ABI by pointer.
// (iverilog cannot parse a queue of structs.)

TEST_CASE("queue of unpacked structs: element, member, and whole-element access") {
    constexpr std::string_view src = R"(
        typedef struct {
            int         id;
            logic [3:0] tag;
        } pkt_t;
        module m;
            pkt_t q[$];
            pkt_t p, r;
            initial begin
                p.id  = 1;
                p.tag = 4'hA;
                q.push_back(p);
                q.push_back('{id: 2, tag: 4'hB});
                q.push_front('{id: 9, tag: 4'hC});
                $display("n=%0d", q.size());
                $display("e %0d %0h %0d %0h %0d %0h", q[0].id, q[0].tag, q[1].id, q[1].tag, q[2].id, q[2].tag);
                // Whole-element read, then write.
                r = q[1];
                q[2] = r;
                $display("r %0d %0h e2 %0d %0h", r.id, r.tag, q[2].id, q[2].tag);
                // Member write through the element.
                q[0].id = 77;
                $display("m %0d", q[0].id);
                // q[$] is the last element.
                $display("last %0d", q[$].id);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=3\n"
                              "e 9 c 1 a 2 b\n"
                              "r 1 a e2 1 a\n"
                              "m 77\n"
                              "last 1\n");
}

TEST_CASE("queue of unpacked structs: pop, insert, delete, foreach") {
    constexpr std::string_view src = R"(
        typedef struct {
            int a;
            int b;
        } pair_t;
        module m;
            pair_t q[$];
            pair_t r;
            int    sum;
            initial begin
                q.push_back('{a: 1, b: 10});
                q.push_back('{a: 2, b: 20});
                q.push_back('{a: 3, b: 30});
                // A pop yields the whole element by value.
                r = q.pop_front();
                $display("pop %0d %0d n=%0d", r.a, r.b, q.size());
                r = q.pop_back();
                $display("pop %0d %0d n=%0d", r.a, r.b, q.size());
                q.insert(0, '{a: 7, b: 70});
                q.insert(2, '{a: 8, b: 80});
                foreach (q[i]) begin
                    sum += q[i].a + q[i].b;
                    $display("fe %0d %0d %0d", i, q[i].a, q[i].b);
                end
                $display("sum=%0d", sum);
                q.delete(1);
                $display("del n=%0d %0d %0d", q.size(), q[0].a, q[1].a);
                q.delete();
                $display("clr n=%0d", q.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "pop 1 10 n=2\n"
                              "pop 3 30 n=1\n"
                              "fe 0 7 70\n"
                              "fe 1 2 20\n"
                              "fe 2 8 80\n"
                              "sum=187\n"
                              "del n=2 7 8\n"
                              "clr n=0\n");
}

TEST_CASE("queue of unpacked structs: out-of-range and empty-pop defaults") {
    // LRM 7.10.2 / Table 7-1: an invalid element read yields the element type's
    // power-on image, per leaf -- 0 for a 2-state leaf, x for a 4-state one -- and
    // an out-of-range write is dropped. An empty pop yields the same image.
    constexpr std::string_view src = R"(
        typedef struct {
            int         two;
            logic [3:0] four;
        } mix_t;
        module m;
            mix_t q[$];
            mix_t r;
            initial begin
                r = q[0];
                $display("empty %0d %0h", r.two, r.four);
                r = q.pop_front();
                $display("pop %0d %0h", r.two, r.four);
                q.push_back('{two: 5, four: 4'h5});
                r = q[99];
                $display("oob %0d %0h", r.two, r.four);
                // Dropped, not a heap write past the live length.
                q[99] = '{two: 6, four: 4'h6};
                q[99].two = 7;
                $display("kept %0d %0h n=%0d", q[0].two, q[0].four, q.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "empty 0 x\n"
                              "pop 0 x\n"
                              "oob 0 x\n"
                              "kept 5 5 n=1\n");
}

TEST_CASE("queue of unpacked structs: nested array member and deep copy") {
    constexpr std::string_view src = R"(
        typedef struct {
            int         v;
            logic [7:0] b[2];
        } nest_t;
        module m;
            nest_t q[$], c[$];
            nest_t n;
            initial begin
                n.v    = 7;
                n.b[0] = 8'h11;
                n.b[1] = 8'h22;
                q.push_back(n);
                // An element select INSIDE the element: two GEP levels over one
                // heap-anchored root.
                q[0].b[1] = 8'h33;
                $display("q %0d %0h %0h", q[0].v, q[0].b[0], q[0].b[1]);
                // A whole-queue copy is a deep copy: the copy's elements are its own.
                c = q;
                c[0].b[0] = 8'hFF;
                c[0].v    = 8;
                $display("q %0d %0h c %0d %0h", q[0].v, q[0].b[0], c[0].v, c[0].b[0]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "q 7 11 33\n"
                              "q 7 11 c 8 ff\n");
}

TEST_CASE("queue of unpacked structs: bound, slice, concat, and literals") {
    constexpr std::string_view src = R"(
        typedef struct { int a; } t;
        module m;
            t q[$], s[$];
            t bq[$:1];
            initial begin
                q = '{t'{a: 1}, t'{a: 2}, t'{a: 3}};
                $display("lit %0d %0d %0d %0d", q.size(), q[0].a, q[1].a, q[2].a);
                s = q[1:2];
                $display("sl %0d %0d %0d", s.size(), s[0].a, s[1].a);
                q = {q, t'{a: 4}};
                $display("cc %0d %0d", q.size(), q[3].a);
                bq.push_back(t'{a: 1});
                bq.push_back(t'{a: 2});
                bq.push_back(t'{a: 3});
                $display("bd %0d %0d", bq.size(), bq[$].a);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "lit 3 1 2 3\n"
                              "sl 2 2 3\n"
                              "cc 4 4\n"
                              "bd 2 2\n");
}

TEST_CASE("queue of unpacked structs: subroutine ABI, class property, struct member") {
    constexpr std::string_view src = R"(
        typedef struct { int a; } t;
        typedef struct {
            t   q[$];
            int n;
        } outer_t;
        class C;
            t q[$];
        endclass
        module m;
            t       src[$];
            outer_t o;
            C       c;
            function automatic int total(t f[$]);
                int s = 0;
                foreach (f[i]) s += f[i].a;
                return s;
            endfunction
            task automatic append(inout t f[$]);
                f.push_back(t'{a: 100});
            endtask
            initial begin
                src.push_back(t'{a: 5});
                src.push_back(t'{a: 6});
                $display("total=%0d", total(src));
                append(src);
                $display("io %0d %0d", src.size(), src[2].a);
                o.q.push_back(t'{a: 3});
                o.q[0].a = 4;
                $display("mem %0d %0d", o.q.size(), o.q[0].a);
                c = new;
                c.q.push_back(t'{a: 1});
                c.q[0].a = 9;
                $display("prop %0d %0d", c.q.size(), c.q[0].a);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "total=11\n"
                              "io 3 100\n"
                              "mem 1 4\n"
                              "prop 1 9\n");
}

TEST_CASE("nonblocking whole-queue assignment with aggregate elements") {
    constexpr std::string_view src = R"(
        typedef struct { int a; } t;
        module m;
            t     q[$], d[$];
            logic clk = 0;
            initial begin
                d.push_back(t'{a: 2});
                #1 clk = 1;
                #1 $display("nba %0d %0d", q.size(), q[0].a);
                $finish;
            end
            always @(posedge clk) q <= d;
        endmodule
    )";
    CHECK(run_capture(src) == "nba 1 2\n");
}

// -- Aggregate elements with managed leaves (rt_elem_ops kind 4) ----------------
//
// A string (or, later, container) leaf inside an element is heap-owning, so the
// element cannot be copied or freed as bytes. The element descriptor lists the
// leaves in order of offset, and the runtime deep-copies each leaf and raw-copies
// the gaps between them. Run under ASan/LSan, so a missed free or a
// double free fails the case rather than passing quietly.

TEST_CASE("queue of structs with a string member") {
    constexpr std::string_view src = R"(
        typedef struct {
            int    id;
            string name;
        } rec_t;
        module m;
            rec_t q[$];
            rec_t r;
            initial begin
                q.push_back('{id: 1, name: "alpha"});
                q.push_back('{id: 2, name: "beta"});
                $display("n=%0d %0d %s %0d %s", q.size(), q[0].id, q[0].name, q[1].id, q[1].name);
                // A string leaf written through the element.
                q[0].name = "ALPHA";
                $display("w %s", q[0].name);
                // A whole-element read is a deep copy: the copy's string is its own.
                r = q[1];
                r.name = "local";
                $display("r %s q1 %s", r.name, q[1].name);
                // ... and so is a whole-element write.
                q[0] = r;
                r.name = "changed";
                $display("q0 %s r %s", q[0].name, r.name);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=2 1 alpha 2 beta\n"
                              "w ALPHA\n"
                              "r local q1 beta\n"
                              "q0 local r changed\n");
}

// LRM 7.2.2, 7.6: every member of every element is copied. 15.5.5: a copied event is the same
// event. 7.5.1, Table 6-7: a new element has the default of its type, and an event of its own.
TEST_CASE("an array of structs in an element of a queue or dynamic array") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { string s; int n; event e; } part_t;
            typedef struct { byte b; part_t p[3]; string t; } rec_t;
            rec_t x, q[$], c[$], d[];
            initial begin
                x.b = 1; x.t = "tail";
                foreach (x.p[i]) begin
                    x.p[i].s = $sformatf("part %0d, long enough to live on the heap", i);
                    x.p[i].n = 10 + i;
                end
                q.push_back(x);
                c = q;
                c[0].p[1].s = "changed"; c[0].p[1].n = 99;
                foreach (x.p[i])
                    $display("%s %0d %0d", q[0].p[i].s, q[0].p[i].n, q[0].p[i].e == x.p[i].e);
                $display("%s %0d %s", c[0].p[1].s, c[0].p[1].n, c[0].t);
                d = new[2];
                $display("[%s] %0d %0d %0d", d[1].p[2].s, d[1].p[2].n,
                         d[0].p[0].e == d[0].p[1].e, d[0].p[0].e == d[1].p[0].e);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "part 0, long enough to live on the heap 10 1\n"
                              "part 1, long enough to live on the heap 11 1\n"
                              "part 2, long enough to live on the heap 12 1\n"
                              "changed 99 tail\n"
                              "[] 0 0 0\n");
}

TEST_CASE("popping a managed element repeatedly frees what it replaces") {
    // The runtime RELOCATES a popped element into a body-lifetime buffer, so the
    // buffer owns its string: the next pop must free the previous one, and the last
    // must be freed at the body's exit. LSan is the assertion.
    constexpr std::string_view src = R"(
        typedef struct {
            int    id;
            string name;
        } rec_t;
        module m;
            rec_t q[$];
            rec_t r;
            initial begin
                for (int i = 0; i < 4; i++) begin
                    q.push_back('{id: i, name: $sformatf("item-%0d-with-a-heap-tail", i)});
                end
                while (q.size() > 0) begin
                    r = q.pop_front();
                    $display("pop %0d %s", r.id, r.name);
                end
                // An empty pop yields the element default, not the last value.
                r = q.pop_back();
                $display("empty %0d [%s]", r.id, r.name);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "pop 0 item-0-with-a-heap-tail\n"
                              "pop 1 item-1-with-a-heap-tail\n"
                              "pop 2 item-2-with-a-heap-tail\n"
                              "pop 3 item-3-with-a-heap-tail\n"
                              "empty 0 []\n");
}

TEST_CASE("managed leaves survive copy, delete and an array-of-strings member") {
    constexpr std::string_view src = R"(
        typedef struct {
            string tags[2];
            int    n;
        } tags_t;
        module m;
            tags_t t[$], c[$];
            initial begin
                t.push_back('{tags: '{"x", "y"}, n: 2});
                // One leaf-table entry per array element, in ascending offset order.
                t[0].tags[1] = "a-much-longer-tag-that-heap-allocates";
                $display("t %s %s %0d", t[0].tags[0], t[0].tags[1], t[0].n);
                // A whole-queue copy deep-copies every leaf of every element.
                c = t;
                c[0].tags[0] = "replaced";
                $display("t %s c %s", t[0].tags[0], c[0].tags[0]);
                // Clearing frees each element's leaves.
                c.delete();
                t.delete();
                $display("n=%0d %0d", t.size(), c.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "t x a-much-longer-tag-that-heap-allocates 2\n"
                              "t x c replaced\n"
                              "n=0 0\n");
}

TEST_CASE("dynamic array of structs with a string member") {
    constexpr std::string_view src = R"(
        typedef struct {
            int    id;
            string name;
        } rec_t;
        module m;
            rec_t d[];
            initial begin
                d = new[2];
                // A fresh element's string leaf powers on empty, not garbage.
                $display("init %0d [%s]", d[0].id, d[0].name);
                d[0] = '{id: 9, name: "dyn-element-with-a-heap-tail"};
                d[1].name = "second";
                $display("d %0d %s %s", d.size(), d[0].name, d[1].name);
                d.delete();
                $display("del %0d", d.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "init 0 []\n"
                              "d 2 dyn-element-with-a-heap-tail second\n"
                              "del 0\n");
}

// -- Nested container elements (LRM 7.10 with 7.5) -----------------------------
//
// `int q[$][$]`: the element slot holds the inner container's handle and the
// element descriptor chains through rt_elem_ops::inner, so the runtime deep-copies
// and frees the inner container per element. `q[i]` is a handle lvalue, so the
// inner container's own methods work on it unchanged.

TEST_CASE("queue of queues: copy semantics, nested access, nested foreach") {
    constexpr std::string_view src = R"(
        module m;
            int qq[$][$];
            int inner[$];
            int row[$];
            initial begin
                inner.push_back(1);
                inner.push_back(2);
                qq.push_back(inner);
                inner.push_back(3);
                qq.push_back(inner);
                // Each push took a deep copy, so the two elements differ and the
                // source is independent of both.
                $display("n=%0d %0d %0d src=%0d", qq.size(), qq[0].size(), qq[1].size(), inner.size());
                $display("e %0d %0d %0d", qq[0][0], qq[1][1], qq[1][2]);
                // A method on the inner container mutates the element in place.
                qq[0].push_back(99);
                $display("m %0d %0d src=%0d", qq[0].size(), qq[0][$], inner.size());
                // A whole-element read is a deep copy too.
                row = qq[1];
                row.push_back(7);
                $display("row %0d qq1 %0d", row.size(), qq[1].size());
                foreach (qq[i]) begin
                    foreach (qq[i][j]) $display("fe %0d %0d %0d", i, j, qq[i][j]);
                end
                qq.delete();
                $display("clr %0d", qq.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=2 2 3 src=3\n"
                              "e 1 2 3\n"
                              "m 3 99 src=3\n"
                              "row 4 qq1 3\n"
                              "fe 0 0 1\n"
                              "fe 0 1 2\n"
                              "fe 0 2 99\n"
                              "fe 1 0 1\n"
                              "fe 1 1 2\n"
                              "fe 1 2 3\n"
                              "clr 0\n");
}

TEST_CASE("queue of queues: assignment-pattern literal, whole assignment, and self-slice") {
    // A pattern element is one outer element regardless of its OWN type (LRM
    // 5.11 / 7.10.2): `'{'{1,2}, '{3,4}}`'s two pieces are each a whole INNER
    // queue to push, never spliced -- unlike a CONCATENATION operand, which
    // splices when it is itself a queue (LRM 11.4.12). append_queue_pieces
    // used to test `is_queue(*op)` for a pattern piece the same way it does
    // for a concatenation operand, so `'{1,2}` (whose static type is `int[$]`,
    // matching the OUTER queue's own element type) was read as a source to
    // splice through the OUTER container's element stride instead of pushed
    // as one element through its own -- silent corruption (a queue-handle-sized
    // stride walk over a 2-int buffer) that hung or SIGFPE'd at run time
    // rather than refusing at compile time.
    constexpr std::string_view src = R"(
        module m;
            int qq[$][$];
            int rr[$][$];
            initial begin
                qq = '{ '{1,2}, '{3,4}, '{5,6} };
                $display("lit %0d %0d %0d %0d", qq.size(), qq[0].size(), qq[1][1], qq[2][0]);
                // Whole assignment between two distinct queue-of-queue handles.
                rr = qq;
                rr[0].push_back(99);
                $display("whole %0d %0d %0d", rr.size(), rr[0].size(), qq[0].size());
                // Self-slice (LRM 7.10.4's delete(0) equivalent), one level up:
                // the source read (qq's own elements) and the destination build
                // (a fresh temp) never alias, same as the scalar-element case.
                qq = qq[1:$];
                $display("self-slice %0d %0d %0d", qq.size(), qq[0][0], qq[1][0]);
                // Unsized literal clears a queue-of-queues exactly as it does a
                // queue of scalars.
                qq = {};
                $display("clear %0d", qq.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "lit 3 2 4 5\n"
                              "whole 3 3 2\n"
                              "self-slice 2 3 5\n"
                              "clear 0\n");
}

TEST_CASE("queue of queues: a queue-typed concatenation operand is one element, not a splice") {
    // `IQ q0[$]` with `IQ` = `int[$]`: in `{q0, mk(2)}` the operand `q0` is an
    // array OF the target's elements (splice), but `mk(2)` has exactly the
    // target's ELEMENT type, so it is one element (slang binds it as one; LRM
    // 11.4.12 / 10.10). append_queue_pieces used to splice every queue-typed
    // operand, reading `mk(2)`'s int buffer through the outer queue-handle
    // stride; the copy took heap bytes for an inner queue's length and
    // aborted asking for ~510 TiB. Expectations worked from LRM 10.10 and 11.4.12
    // by hand; Verilator agrees (iverilog has no queue-of-queue support).
    constexpr std::string_view src = R"(
        module m;
            typedef int IQ[$];
            IQ q0[$];
            function automatic IQ mk(int n);
                IQ r;
                for (int i = 0; i < n; i++) r.push_back(10*n + i);
                return r;
            endfunction
            initial begin
                q0 = {q0, mk(2)};
                $display("a %0d %0d %0d %0d", q0.size(), q0[0].size(), q0[0][0], q0[0][1]);
                q0 = {mk(1), q0};
                $display("b %0d %0d %0d %0d", q0.size(), q0[0].size(), q0[0][0], q0[1][1]);
                q0.push_back(mk(3));
                $display("c %0d %0d %0d", q0.size(), q0[2].size(), q0[2][2]);
                q0 = {q0, q0};
                $display("d %0d %0d %0d %0d", q0.size(), q0[3].size(), q0[5][2], q0[4][1]);
                foreach (q0[i]) begin
                    $write("q0[%0d]:", i);
                    for (int j = 0; j < q0[i].size(); j++) $write(" %0d", q0[i][j]);
                    $display("");
                end
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a 1 2 20 21\n"
                              "b 2 1 10 21\n"
                              "c 3 3 32\n"
                              "d 6 1 32 21\n"
                              "q0[0]: 10\n"
                              "q0[1]: 20 21\n"
                              "q0[2]: 30 31 32\n"
                              "q0[3]: 10\n"
                              "q0[4]: 20 21\n"
                              "q0[5]: 30 31 32\n");
}

TEST_CASE("mixed nesting: concatenating a dynamic array into a queue of dynamic arrays or of queues") {
    // The same element-vs-splice rule for a queue of dynamic arrays (`mkd(2)`
    // is one element of `qd`), a dynamic array of queues built element-wise,
    // and a dynamic-array VARIABLE converting into a queue-of-queues element
    // (push_back and concatenation): the array-into-queue copy, not a read of
    // the dynamic array's storage as an rt_queue. Expectations worked from the LRM by hand.
    constexpr std::string_view src = R"(
        module m;
            typedef int IQ[$];
            typedef int ID[];
            IQ q0[$];
            ID qd[$];
            IQ dq[];
            int dv[];
            function automatic IQ mk(int n);
                IQ r;
                for (int i = 0; i < n; i++) r.push_back(10*n + i);
                return r;
            endfunction
            function automatic ID mkd(int n);
                ID r;
                r = new[n];
                foreach (r[i]) r[i] = 100*n + i;
                return r;
            endfunction
            initial begin
                qd = {qd, mkd(2)};
                qd = {mkd(1), qd};
                qd.push_back(mkd(3));
                qd = {qd, qd};
                $display("qd %0d %0d %0d %0d", qd.size(), qd[0][0], qd[1][1], qd[5][2]);
                dq = new[2];
                dq[0] = mk(2);
                dq[1] = mk(1);
                $display("dq %0d %0d %0d %0d", dq.size(), dq[0][1], dq[1][0], dq[1].size());
                dv = new[2];
                dv[0] = 7;
                dv[1] = 8;
                q0.push_back(dv);
                q0 = {q0, dv};
                $display("dv %0d %0d %0d %0d", q0.size(), q0[0].size(), q0[1][1], q0[0][0]);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "qd 6 100 201 302\n"
                              "dq 2 21 10 1\n"
                              "dv 2 2 8 7\n");
}

TEST_CASE("an out-of-range nested container element is empty, and writes to it vanish") {
    // LRM 7.4.5 through a container-valued element: the read is the type's default
    // (an EMPTY container), and a mutating method on it must not touch the heap
    // buffer past its length. Both ride the per-element-type sink handle.
    constexpr std::string_view src = R"(
        module m;
            int qq[$][$];
            int inner[$];
            initial begin
                inner.push_back(1);
                qq.push_back(inner);
                $display("oob %0d", qq[9].size());
                qq[9].push_back(5);
                // Still empty, and the live element is untouched.
                $display("after %0d %0d %0d", qq[9].size(), qq.size(), qq[0].size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "oob 0\n"
                              "after 0 1 1\n");
}

TEST_CASE("popping a nested container hands back its handle and frees the old one") {
    constexpr std::string_view src = R"(
        module m;
            int qq[$][$];
            int row[$];
            initial begin
                // `tmp` is cleared per row rather than redeclared: a block-scoped
                // container local is not re-initialized on re-entry (a separate gap),
                // and this case is about the pops.
                int tmp[$];
                for (int k = 0; k < 3; k++) begin
                    tmp.delete();
                    for (int j = 0; j <= k; j++) tmp.push_back(j);
                    qq.push_back(tmp);
                end
                while (qq.size() > 0) begin
                    row = qq.pop_front();
                    $display("pop %0d %0d", row.size(), row[$]);
                end
                // An empty pop yields an empty container, not the last one.
                row = qq.pop_back();
                $display("empty %0d", row.size());
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "pop 1 0\n"
                              "pop 2 1\n"
                              "pop 3 2\n"
                              "empty 0\n");
}

TEST_CASE("mixed nesting: queue of dynamic arrays, dynamic array of queues, three deep") {
    constexpr std::string_view src = R"(
        module m;
            int qd[$][];
            int dq[][$];
            int q3[$][$][$];
            int d[];
            int q[$];
            int i2[$][$];
            int i1[$];
            initial begin
                d = new[2];
                d[0] = 5;
                d[1] = 6;
                qd.push_back(d);
                qd[0][1] = 9;
                $display("qd %0d %0d %0d %0d", qd.size(), qd[0].size(), qd[0][1], d[1]);
                dq = new[2];
                q.push_back(3);
                dq[0] = q;
                dq[0].push_back(4);
                $display("dq %0d %0d %0d %0d", dq.size(), dq[0].size(), dq[0][1], dq[1].size());
                i1.push_back(7);
                i2.push_back(i1);
                q3.push_back(i2);
                $display("q3 %0d %0d %0d %0d", q3.size(), q3[0].size(), q3[0][0].size(), q3[0][0][0]);
                q3.delete();
                qd.delete();
                dq.delete();
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "qd 1 2 9 6\n"
                              "dq 2 2 4 0\n"
                              "q3 1 1 1 7\n");
}

TEST_CASE("a struct element with a queue member deep-copies that member") {
    constexpr std::string_view src = R"(
        typedef struct {
            int n;
            int q[$];
        } t;
        module m;
            t outer[$];
            initial begin
                t x;
                x.n = 1;
                x.q.push_back(5);
                outer.push_back(x);
                $display("o %0d %0d %0d %0d", outer.size(), outer[0].n, outer[0].q.size(), outer[0].q[0]);
                // The element's queue is its own: pushing to it leaves x alone.
                outer[0].q.push_back(6);
                $display("m %0d %0d", outer[0].q.size(), x.q.size());
                // And out of range it vanishes, rather than writing past the buffer.
                outer[9].q.push_back(7);
                $display("oob %0d %0d", outer[9].q.size(), outer.size());
                outer.delete();
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "o 1 1 1 5\n"
                              "m 2 1\n"
                              "oob 0 1\n");
}

TEST_CASE("an associative-array element deep-copies per element") {
    // rt_elem_assoc (kind 5) drives an assoc element's lifecycle exactly as
    // rt_elem_queue drives a nested queue's: the slot holds its handle and the
    // descriptor chains through `inner`, so a push deep-copies the map and a pop or
    // a whole-queue teardown frees it. No oracle: iverilog cannot parse an
    // associative-array declaration at all.
    constexpr std::string_view src = R"(
        module m;
            int q[$][string];
            int m0[string];
            initial begin
                m0["a"] = 1;
                m0["b"] = 2;
                q.push_back(m0);
                m0["c"] = 3;
                q.push_back(m0);
                $display("n=%0d e0=%0d e1=%0d", q.size(), q[0].num(), q[1].num());
                $display("a0=%0d c1=%0d", q[0]["a"], q[1]["c"]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=2 e0=2 e1=3\na0=1 c1=3\n");
}

// -- Operations over a non-scalar element --------------------------------------

TEST_CASE("locator and reduction methods over struct elements, keyed by a clause") {
    // 7.12.1 / 7.12.3 through an aggregate element: the clause supplies the key, the
    // iterator variable binds by aggregate copy, and a locator's result queue
    // receives whole elements.
    constexpr std::string_view src = R"(
        typedef struct {
            int a;
            int b;
        } t;
        module m;
            t   q[$], r[$];
            int idx[$];
            initial begin
                q.push_back('{a: 1, b: 10});
                q.push_back('{a: 5, b: 50});
                q.push_back('{a: 3, b: 30});
                r = q.find(x) with (x.a > 2);
                $display("find %0d %0d %0d", r.size(), r[0].a, r[1].a);
                idx = q.find_index(x) with (x.a == 3);
                $display("idx %0d %0d", idx.size(), idx[0]);
                r = q.find_first(x) with (x.b > 5);
                $display("first %0d %0d", r.size(), r[0].a);
                r = q.min(x) with (x.a);
                $display("min %0d %0d", r.size(), r[0].a);
                r = q.max(x) with (x.b);
                $display("max %0d %0d", r.size(), r[0].b);
                $display("sum %0d", q.sum(x) with (x.a));
                // Dedup by the clause's key: two elements share key 1.
                r = q.unique(x) with (x.a > 2);
                $display("uniq %0d %0d %0d", r.size(), r[0].a, r[1].a);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "find 2 5 3\n"
                              "idx 1 2\n"
                              "first 1 1\n"
                              "min 1 1\n"
                              "max 1 50\n"
                              "sum 9\n"
                              "uniq 2 1 5\n");
}

TEST_CASE("equality of containers with aggregate, nested and wide elements") {
    // LRM 11.4.5 / 7.10: equal sizes and equal elements, X-propagating. The flat
    // runtime comparator cannot read any of these element shapes, so the walk is
    // built per element pair.
    constexpr std::string_view src = R"(
        typedef struct {
            int         a;
            logic [3:0] f;
        } t;
        module m;
            t            p[$], q[$];
            int          n1[$][$], n2[$][$];
            int          r[$];
            logic [95:0] w1[$], w2[$];
            initial begin
                p.push_back('{a: 1, f: 4'h2});
                q.push_back('{a: 1, f: 4'h2});
                $display("agg %0b", p == q);
                q[0].a = 9;
                $display("ne %0b %0b", p == q, p != q);
                q[0].a = 1;
                q.push_back('{a: 2, f: 4'h3});
                $display("size %0b", p == q);
                // An unknown leaf makes the whole compare x, not 0.
                q.delete();
                q.push_back('{a: 1, f: 4'hx});
                $display("x %0b", p == q);
                r.push_back(5);
                n1.push_back(r);
                n2.push_back(r);
                $display("nest %0b", n1 == n2);
                n2[0].push_back(6);
                $display("nest2 %0b", n1 == n2);
                w1.push_back(96'hdead_beef_cafe_babe_1234_5678);
                w2.push_back(96'hdead_beef_cafe_babe_1234_5678);
                $display("wide %0b", w1 == w2);
                w2[0] = 96'h1;
                $display("wide2 %0b", w1 == w2);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "agg 1\n"
                              "ne 0 1\n"
                              "size 0\n"
                              "x x\n"
                              "nest 1\n"
                              "nest2 0\n"
                              "wide 1\n"
                              "wide2 0\n");
}

TEST_CASE("%p of a container with a non-scalar or wide element") {
    // LRM 21.2.1.6 over the live element count. The runtime formatter renders from a
    // flat descriptor (one word, no member names), so an aggregate, a nested
    // container, a wide element and a tagged union render through the frontend loop
    // instead -- reusing the ordinary aggregate expansion, hence the member names.
    constexpr std::string_view src = R"(
        typedef struct {
            int         a;
            logic [3:0] f;
            string      s;
        } t;
        typedef union tagged packed {
            logic [7:0] i;
            logic [7:0] f;
        } tu_t;
        module m;
            t            q[$];
            int          n[$][$];
            int          r[$], e[$];
            logic [95:0] w[$];
            tu_t         u[$];
            initial begin
                q.push_back('{a: 1, f: 4'h2, s: "hi"});
                q.push_back('{a: -3, f: 4'hx, s: ""});
                $display("q=%p", q);
                r.push_back(5);
                r.push_back(6);
                n.push_back(r);
                n.push_back(e);
                $display("n=%p", n);
                $display("empty=%p", e);
                w.push_back(96'h1_0000_0000_0000_0000);
                $display("w=%p", w);
                u.push_back(tagged i 8'h7);
                $display("u=%p", u);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "q='{'{a:1, f:2, s:\"hi\"}, '{a:-3, f:x, s:\"\"}}\n"
                              "n='{'{5, 6}, '{}}\n"
                              "empty='{}\n"
                              "w='{18446744073709551616}\n"
                              "u='{'{i:7}}\n");
}

// LRM 7.4.5 / 7.10: the index value is compared with the size at its own width
// and signedness, so a 2-bit signed -1 is out of range (it is not 3) and so is a
// 128-bit index of 2**64 + 1 (it is not 1). Out of range reads the Table 7-1
// default (x, or 0 for a 2-state element) and writes nothing. Oracle: the LRM
// text; iverilog agrees on the signed index.
TEST_CASE("a signed narrow or very wide index into a queue is compared at its own width") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] q[$];
            bit   [7:0] bq[$];
            logic signed [1:0] s2;
            logic [127:0]      w;
            initial begin
                for (int k = 0; k < 4; k++) begin q.push_back(8'h30 + k); bq.push_back(8'h30 + k); end
                q.pop_front(); bq.pop_front(); q.push_back(8'h34); bq.push_back(8'h34); // a wrapped ring
                s2 = -1;
                $display("%h %h", q[s2], bq[s2]);
                q[s2] = 8'hee; bq[s2] = 8'hee;
                $display("%h %h", q[3], bq[3]);
                w = 128'h1_0000_0000_0000_0001;
                $display("%h %h", q[w], bq[w]);
                q[w] = 8'hee; bq[w] = 8'hee;
                $display("%h %h", q[1], bq[1]);
                s2 = 1; w = 2;
                $display("%h %h", q[s2], bq[w]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "xx 00\n34 34\nxx 00\n32 32\n32 33\n");
}

// -- The runtime's queue engine as bitcode ---------------------------------------
//
// The rt_queue_* functions are linked into a design as bitcode when this build has it
// (ir::runtime_bitcode_available): push and pop are inlined with the element
// descriptor folded to constants, insert / delete / append_range are copied once per
// descriptor and left out of line, and so are the functions that copy and destroy an
// element that owns heap. Without the bitcode a design calls the runtime's own
// functions, which are the same code, so these cases look at the IR both ways; what the queue computes is held
// to the output main printed before the engine moved, on every element shape the
// descriptor has.

namespace {

// How many times `needle` occurs in `text`.
size_t count_of(const std::string& text, std::string_view needle) {
    size_t n = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) {
        ++n;
    }
    return n;
}

// Every element shape the descriptor has (plain bytes, 4-state, real, string, struct
// with a string, a struct with too many parts to unroll, nested container, event), on
// a ring that wraps and a bound that truncates, and the whole-queue operations that
// copy each element (assign, to and from a dynamic array).
constexpr std::string_view kShapesSource = R"(
    typedef struct { int id; string name; } rec_t;
    typedef struct { int id; string tags[20]; event ev[3]; int n; } big_t;
    module m;
        int   q[$], b[$:2], sl[$];
        logic [20:0] w[$];
        real  rq[$];
        string s[$], s2[$], bs[$:1], sd[];
        rec_t r[$];
        big_t g[$], g2[$];
        int   qq[$][$], inner[$];
        event e[$];
        event ev;
        int    v;
        string t;
        rec_t  x;
        big_t  bx;
        initial begin
            // Plain bytes: both ends, a wrapped ring, the middle.
            for (int i = 0; i < 6; i++) begin q.push_back(i); q.push_front(100 + i); end
            v = q.pop_front(); v = q.pop_back();
            q.insert(3, 77); q.delete(1);
            $display("q %0d %0d %0d %0d", q.size(), q[0], q[$], q[3]);
            sl = q[1:3];
            $display("slice %0d %0d %0d", sl.size(), sl[0], sl[$]);
            // 4-state and real elements.
            for (int i = 0; i < 5; i++) begin w.push_back(i); rq.push_front(i * 1.5); end
            w.insert(2, 21'hx); w.delete(0);
            $display("w %0d %h %h rq %0d %f", w.size(), w[0], w[1], rq.size(), rq[0]);
            // A bound drops from the tail, whichever end pushed.
            for (int i = 0; i < 5; i++) b.push_back(i);
            b.push_front(9);
            $display("b %0d %0d %0d %0d", b.size(), b[0], b[1], b[2]);
            // Strings, long enough to live on the heap, bounded and not, copied whole.
            for (int i = 0; i < 5; i++) s.push_back($sformatf("str-%0d-with-a-heap-tail-long-enough", i));
            s.insert(2, "mid"); s.delete(0);
            t = s.pop_front();
            $display("s %0d %s %s %s", s.size(), t, s[0], s[$]);
            for (int i = 0; i < 4; i++) bs.push_back($sformatf("bounded-%0d-heap-heap-heap-heap-heap-heap", i));
            bs.push_front("front-element-that-lives-on-the-heap-too-long-string");
            $display("bs %0d %s %s", bs.size(), bs[0], bs[1]);
            s2 = s;
            s2[0] = "changed-after-the-copy-so-it-must-not-reach-the-source";
            sd = s2;
            s = sd;
            $display("s2 %0d %s s %s sd %0d", s2.size(), s2[0], s[0], sd.size());
            // A struct with a string member.
            for (int i = 0; i < 4; i++) begin
                x.id = i; x.name = $sformatf("name-%0d-heap-heap-heap-heap-heap", i); r.push_back(x);
            end
            x.id = 9; x.name = "inserted"; r.insert(1, x); r.delete(0);
            x = r.pop_back();
            $display("r %0d %0d %s %s", r.size(), x.id, x.name, r[0].name);
            // A struct with too many parts to unroll: its leaf table is walked in a loop,
            // string leaves and event leaves alike.
            for (int i = 0; i < 3; i++) begin
                bx.id = i; bx.n = 10 + i;
                bx.tags[0]  = $sformatf("first-%0d-heap-heap-heap-heap-heap-heap", i);
                bx.tags[19] = $sformatf("last-%0d-heap-heap-heap-heap-heap-heap", i);
                g.push_back(bx);
            end
            bx.id = 7; g.insert(1, bx); g.delete(0);
            g2 = g;
            g2[0].tags[19] = "changed-after-the-copy";
            bx = g.pop_back();
            $display("g %0d %0d %0d %s %s g2 %0d %s %s", g.size(), bx.id, bx.n, bx.tags[0], bx.tags[19],
                     g2.size(), g2[0].tags[19], g[0].tags[19]);
            // Containers of containers.
            for (int i = 0; i < 3; i++) begin inner.push_back(i); qq.push_back(inner); end
            qq.insert(1, inner); qq.delete(0);
            $display("qq %0d %0d %0d", qq.size(), qq[0].size(), qq[$].size());
            // Events: a slot per push, one object across a copy.
            e.push_back(ev); e.push_back(ev); e.insert(1, ev); e.delete(0);
            $display("e %0d", e.size());
            $finish;
        end
    endmodule
)";

} // namespace

TEST_CASE("every queue element shape computes what it did before the engine was linked in") {
    CHECK(run_capture(kShapesSource) ==
          "q 10 104 4 101\n"
          "slice 3 102 101\n"
          "w 5 000001 xxxxxx rq 5 6.000000\n"
          "b 3 9 0 1\n"
          "s 4 str-1-with-a-heap-tail-long-enough mid str-4-with-a-heap-tail-long-enough\n"
          "bs 2 front-element-that-lives-on-the-heap-too-long-string bounded-0-heap-heap-heap-heap-heap-heap\n"
          "s2 4 changed-after-the-copy-so-it-must-not-reach-the-source s "
          "changed-after-the-copy-so-it-must-not-reach-the-source sd 4\n"
          "r 3 3 name-3-heap-heap-heap-heap-heap inserted\n"
          "g 2 2 12 first-2-heap-heap-heap-heap-heap-heap last-2-heap-heap-heap-heap-heap-heap g2 3 "
          "changed-after-the-copy last-2-heap-heap-heap-heap-heap-heap\n"
          "qq 3 3 3\n"
          "e 2\n");
}

TEST_CASE("push and pop are inlined and growing or truncating the ring is a call") {
    constexpr std::string_view src = R"(
        module m;
            int q[$], b[$:2];
            int v;
            initial begin
                for (int i = 0; i < 3; i++) begin
                    q.push_back(1); q.push_front(2);
                    v = q.pop_back(); v = q.pop_front();
                    b.push_back(3);
                end
                $display("%0d", v);
            end
        endmodule
    )";
    const std::string ir = emit_ir(src);
    if (ir::runtime_bitcode_available()) {
        for (const char* name : { "@rt_queue_push_back", "@rt_queue_push_front", "@rt_queue_pop_back",
                                  "@rt_queue_pop_front" }) {
            CAPTURE(name);
            CHECK(count_of(ir, name) == 0);
        }
        CHECK(count_of(ir, "call void @rt_queue_grow") >= 1);
        // Only the bounded queue can overflow, so only it names the drop.
        CHECK(count_of(ir, "call void @rt_queue_drop_tail") == 1);
    } else {
        CHECK(count_of(ir, "call void @rt_queue_push_back") >= 1);
        CHECK(count_of(ir, "call void @rt_queue_pop_front") == 1);
        CHECK(count_of(ir, "@rt_queue_grow") == 0);
    }
}

TEST_CASE("insert and delete are one out-of-line copy per element type") {
    constexpr std::string_view src = R"(
        module m;
            int          q[$];
            logic [20:0] w[$];
            initial begin
                for (int i = 0; i < 3; i++) begin
                    q.push_back(1); q.push_back(2); q.push_back(3);
                    q.insert(1, 4); q.insert(0, 5); q.delete(2); q.delete(0);
                    w.push_back(1); w.insert(0, 2); w.delete(1);
                end
                $display("%0d %0d", q.size(), w.size());
            end
        endmodule
    )";
    const std::string ir = emit_ir(src);
    if (ir::runtime_bitcode_available()) {
        // The generic functions are gone; each element type has its own copy, called
        // from every site that names it.
        CHECK(count_of(ir, "@rt_queue_insert(") == 0);
        CHECK(count_of(ir, "@rt_queue_delete_idx(") == 0);
        CHECK(count_of(ir, "define internal void @rt_queue_insert.") == 2);
        CHECK(count_of(ir, "define internal void @rt_queue_delete_idx.") == 2);
        CHECK(count_of(ir, "call void @rt_queue_insert.") == 3);
        CHECK(count_of(ir, "call void @rt_queue_delete_idx.") == 3);
    } else {
        CHECK(count_of(ir, "call void @rt_queue_insert(") == 3);
        CHECK(count_of(ir, "call void @rt_queue_delete_idx(") == 3);
    }
}

// An `initial` block outside its loops runs once, and an engine function inlined or
// copied there is compile time that never pays for itself: the call stays a call of the
// runtime's function, and a design whose queue operations are all like that links no
// engine code at all.
TEST_CASE("a queue operation that runs once is a call into the runtime") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            string s[$];
            int v;
            initial begin
                q.push_back(1); q.push_front(2); q.insert(1, 3);
                s.push_back("a");
                v = q.pop_back(); v = q.pop_front();
                q.delete(0);
                $display("%0d %0d", v, q.size());
            end
        endmodule
    )";
    const std::string ir = emit_ir(src);
    CHECK(count_of(ir, "call void @rt_queue_push_back(") == 2);
    CHECK(count_of(ir, "call void @rt_queue_push_front(") == 1);
    CHECK(count_of(ir, "call void @rt_queue_pop_back(") == 1);
    CHECK(count_of(ir, "call void @rt_queue_pop_front(") == 1);
    CHECK(count_of(ir, "call void @rt_queue_insert(") == 1);
    CHECK(count_of(ir, "call void @rt_queue_delete_idx(") == 1);
    CHECK(count_of(ir, "define internal void @rt_queue_") == 0);
    CHECK(count_of(ir, "@rt_queue_grow") == 0);
}

// What runs more than once is inlined or copied, and what runs once in the same module
// is still the runtime's call: the engine's functions do not come into the module under
// the runtime's names, where the optimizer would inline them there too.
TEST_CASE("a module with queue operations that run once and ones that repeat links the engine for the latter") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int v;
            initial begin
                q.push_back(1);
                for (int i = 0; i < 3; i++) q.push_back(i);
                v = q.pop_front();
                $display("%0d", v);
            end
        endmodule
    )";
    const std::string ir = emit_ir(src);
    if (ir::runtime_bitcode_available()) {
        CHECK(count_of(ir, "call void @rt_queue_push_back(") == 1);
        CHECK(count_of(ir, "define internal void @rt_queue_push_back") == 0);
        CHECK(count_of(ir, "call void @rt_queue_pop_front(") == 1);
        CHECK(count_of(ir, "call void @rt_queue_grow") >= 1);
    } else {
        CHECK(count_of(ir, "call void @rt_queue_push_back(") == 2);
    }
}

// A subroutine and an `always` block run again whoever calls or wakes them, and a
// `forever` loop in an `initial` block does too.
TEST_CASE("queue operations in a subroutine, an always block and a forever loop are inlined") {
    constexpr std::string_view src = R"(
        module m;
            int q[$], r[$], t[$];
            bit clk = 0;
            function automatic void put(int x); q.push_back(x); endfunction
            always @(posedge clk) r.push_back(1);
            initial begin
                put(1);
                forever begin t.push_back(2); #1 clk = ~clk; end
            end
        endmodule
    )";
    const std::string ir = emit_ir(src);
    if (ir::runtime_bitcode_available()) {
        CHECK(count_of(ir, "@rt_queue_push_back") == 0);
    } else {
        CHECK(count_of(ir, "call void @rt_queue_push_back(") == 3);
    }
}

TEST_CASE("a string element is copied by a direct call to the string runtime") {
    constexpr std::string_view src = R"(
        module m;
            string q[$];
            string t;
            initial begin
                for (int i = 0; i < 3; i++) begin
                    q.push_back("hello");
                    t = q.pop_front();
                end
                $display("%s", t);
            end
        endmodule
    )";
    const std::string ir = emit_ir(src);
    CHECK(count_of(ir, "call void @rt_string_assign") >= 1);
    if (ir::runtime_bitcode_available()) {
        // What copies the element was made for its descriptor and inlined
        // where the push was: nothing is called through a pointer loaded from it. The
        // scheduler's drain loop resumes and destroys processes through their coroutine
        // frames, the only indirect calls a design has without the descriptor.
        CHECK(count_of(ir, "@rt_queue_push_back") == 0);
        const size_t drain = ir.find("define internal void @sim_drain(");
        REQUIRE(drain != std::string::npos);
        const size_t drain_end = ir.find("\n}\n", drain);
        REQUIRE(drain_end != std::string::npos);
        CHECK(count_of(ir.substr(0, drain) + ir.substr(drain_end), "call void %") == 0);
    } else {
        CHECK(count_of(ir, "call void @rt_queue_push_back") == 1);
    }
}

// `string tags[200]` is 200 strings to copy and to destroy. A statement for each would make the
// code as long as the element is wide.
TEST_CASE("the code that copies and destroys an element does not grow with a large array in it") {
    const auto ir_for = [](uint32_t tags) {
        return emit_ir("module m; typedef struct { int id; string tags[" + std::to_string(tags) + R"(]; int n; } rec_t;
            rec_t q[$], x;
            initial begin
                for (int i = 0; i < 3; i++) begin q.push_back(x); q.delete(0); end
                $display("%0d", q.size());
            end
        endmodule)");
    };
    const std::string some = ir_for(200);
    const std::string more = ir_for(400);
    for (const char* call : { "call void @rt_string_assign(", "call void @rt_string_deinit(" }) {
        CAPTURE(call);
        CHECK(count_of(some, call) == count_of(more, call));
        CHECK(count_of(some, call) < 10);
        if (ir::runtime_bitcode_available()) {
            CHECK(count_of(some, call) >= 1);
        }
    }
}

// A parameterized class or package repeated over a design has many types of one layout.
TEST_CASE("element types of one layout share the code made for them") {
    const std::string ir = emit_ir(R"(
        module m;
            typedef struct { int a; string b; } first_t;
            typedef struct { int c; string d; } second_t;
            typedef struct { string e; int f; } other_t;
            first_t  q1[$], x1;
            second_t q2[$], x2;
            other_t  q3[$], x3;
            initial
                for (int i = 0; i < 3; i++) begin
                    q1.insert(0, x1); q2.insert(0, x2); q3.insert(0, x3);
                end
        endmodule
    )");
    CHECK(count_of(ir, "define internal void @rt_queue_insert.") == (ir::runtime_bitcode_available() ? 2 : 0));
}

TEST_CASE("a design with no queue links no runtime bitcode") {
    constexpr std::string_view src = R"(
        module m;
            int a;
            initial begin a = 1; $display("%0d", a); end
        endmodule
    )";
    CHECK(count_of(emit_ir(src), "rt_queue_") == 0);
}

// The image also holds the encoder of struct and container keys. Uses that may repeat share
// one copy of it per key layout. A use that runs once is not worth a copy, and neither is a
// key that is only a nested container.
TEST_CASE("a repeated use of a struct key has one encoder for its layout") {
    const std::string ir = emit_ir(R"(
        module m;
            typedef struct { int a; logic [3:0] b; } k1_t;
            typedef struct { int c; logic [3:0] d; } k2_t;
            typedef struct { byte e; } once_t;
            typedef int q_t[$];
            int    m1[k1_t], m2[k2_t], once[once_t], nested[q_t];
            k1_t   k1;
            k2_t   k2;
            once_t o;
            q_t    q;
            initial begin
                once[o] = 1;
                for (int i = 0; i < 3; i++) begin
                    k1.a = i; k2.c = i;
                    m1[k1] = m2[k2]; m2[k2] = m1[k1];
                    nested[q] = i;
                end
                $display("%0d %0d %0d", m1.num(), once.num(), nested.num());
            end
        endmodule
    )");
    CHECK(count_of(ir, "define internal i64 @rt_key_encode") == (ir::runtime_bitcode_available() ? 1 : 0));
}

// What the image leaves undefined is what a design that links it has to resolve, in
// a JIT against the runtime and in an executable against its libc: functions the
// runtime defines, and nothing else. A toolchain that adds a call of its own (a
// fortified memcpy, a stack-protector failure handler) is found here, on that
// platform, and not by a design that fails to link.
TEST_CASE("the runtime bitcode calls nothing but runtime functions left out of it") {
    if (!ir::runtime_bitcode_available()) {
        MESSAGE("this build has no runtime bitcode; designs call the runtime's queue functions");
        return;
    }
    const std::span<const unsigned char> image = ir::runtime_bitcode_image();
    llvm::LLVMContext                    context;
    auto parsed = llvm::parseBitcodeFile(
      llvm::MemoryBufferRef(llvm::StringRef(reinterpret_cast<const char*>(image.data()), image.size()), "image"),
      context);
    REQUIRE_MESSAGE(bool(parsed), "the embedded runtime bitcode does not parse");
    const llvm::Module&   module = **parsed;
    std::set<std::string> undefined;
    for (const llvm::Function& f : module) {
        if (f.isDeclaration() && !f.isIntrinsic()) {
            undefined.insert(f.getName().str());
        }
    }
    CHECK(undefined == std::set<std::string>{ "rt_assoc_assign",
                                              "rt_assoc_reset",
                                              "rt_dynarr_assign",
                                              "rt_dynarr_delete",
                                              "rt_gc_identity",
                                              "rt_key_buf_grow",
                                              "rt_key_encode_nested",
                                              "rt_queue_assign",
                                              "rt_queue_delete_all",
                                              "rt_queue_drop_tail",
                                              "rt_queue_grow",
                                              "rt_string_assign",
                                              "rt_string_data",
                                              "rt_string_deinit",
                                              "rt_string_len" });
    // No data of its own, so there is nothing for two copies of the engine to disagree about.
    CHECK(module.global_empty());
}

namespace {

struct Captured {
    std::string out;
    std::string err;
};

// JIT-run a module and capture stdout and stderr, the second being where a bounded
// queue's overflow warning goes.
Captured run_capture_both(std::string_view source) {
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

    ir::run_jit(*r.module);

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
    return { slurp(out_tmp), slurp(err_tmp) };
}

size_t count_of_text(std::string_view hay, std::string_view needle) {
    size_t n = 0;
    for (size_t p = hay.find(needle); p != std::string_view::npos; p = hay.find(needle, p + needle.size())) {
        ++n;
    }
    return n;
}

} // namespace

// A write that leaves a bounded queue `q[$:N]` with more than N+1 elements keeps the
// first N+1, on every path (docs/LRM_NOTES.md, note 6), and says so on stderr once per
// overflowing operation. Oracle: iverilog 13 (`iverilog -g2012`, `vvp -n`) agrees on
// whole assignment from a queue, a dynamic array, a slice and a function result, and on
// push_back / push_front / insert (1 2 3, 9 1 2, 1 7 2) and an assignment pattern
// (51 52 53). It cannot compile a fixed-array source, a nonblocking assignment, a task
// output or a concatenation into a bounded queue (elab assertion / error); those rows
// are the blocking rows' values by the decision of note 6 (the first N+1 kept).
TEST_CASE("a bounded queue keeps its first N+1 elements on every write path") {
    constexpr std::string_view src = R"(
        module m;
            typedef int iq_t[$];
            int qb[$:2];
            int other[$] = '{1, 2, 3, 4, 5};
            int da[];
            int fa[5] = '{11, 12, 13, 14, 15};
            function automatic iq_t mk();
                iq_t r = '{21, 22, 23, 24, 25};
                return r;
            endfunction
            task automatic fill(output iq_t q);
                q = '{31, 32, 33, 34, 35};
            endtask
            task automatic bump(inout iq_t q);
                q.push_back(99); q.push_back(98); q.push_back(97);
            endtask
            task show(string tag);
                $write("%s s=%0d:", tag, qb.size());
                for (int i = 0; i < qb.size(); i++) $write(" %0d", qb[i]);
                $write("\n");
            endtask
            initial begin
                qb = other;                 show("queue");
                qb.delete();
                da = new[5];
                foreach (da[i]) da[i] = 41 + i;
                qb = da;                    show("dynarr");
                qb = fa;                    show("fixed");
                qb = other[0:4];            show("slice");
                qb = mk();                  show("func");
                fill(qb);                   show("taskout");
                qb = '{51, 52, 53, 54};     show("pattern");
                qb = {other, 6};            show("concat");
                qb <= other;                #1 show("nba");
                qb.delete();
                qb.push_back(1); qb.push_back(2); qb.push_back(3); qb.push_back(4);
                show("push_back");
                qb.delete();
                qb.push_back(1); qb.push_back(2); qb.push_back(3); qb.push_front(9);
                show("push_front");
                qb.delete();
                qb.push_back(1); qb.push_back(2); qb.push_back(3); qb.insert(1, 7);
                show("insert");
                qb.delete();
                qb.push_back(1); qb.push_back(2);
                bump(qb);                   show("inout");
                qb = '{7, 8, 9};            show("fits");
            end
        endmodule
    )";
    const Captured c = run_capture_both(src);
    CHECK(c.out ==
          "queue s=3: 1 2 3\n"
          "dynarr s=3: 41 42 43\n"
          "fixed s=3: 11 12 13\n"
          "slice s=3: 1 2 3\n"
          "func s=3: 21 22 23\n"
          "taskout s=3: 31 32 33\n"
          "pattern s=3: 51 52 53\n"
          "concat s=3: 1 2 3\n"
          "nba s=3: 1 2 3\n"
          "push_back s=3: 1 2 3\n"
          "push_front s=3: 9 1 2\n"
          "insert s=3: 1 7 2\n"
          "inout s=3: 1 2 99\n"
          "fits s=3: 7 8 9\n");
    // One warning per overflowing operation: nine whole writes (queue, dynarr, fixed,
    // slice, func, taskout, pattern, concat, nba), the three pushes and the inout copy-back.
    CHECK(count_of_text(c.err, "warning: bounded queue 'qb' overflows") == 13);
    CHECK(count_of_text(c.err, "5 elements do not fit, it holds at most 3 ([$:2])") == 8);
    CHECK(count_of_text(c.err, "4 elements do not fit, it holds at most 3 ([$:2])") == 4);
    CHECK(count_of_text(c.err, "6 elements do not fit, it holds at most 3 ([$:2])") == 1);
}

// Nothing is reported for a queue that is not over its bound or has none, and a bound
// reaches the elements of a container of bounded queues (a queue element is a queue).
TEST_CASE("a queue within its bound, or unbounded, is silent; nested bounded queues truncate") {
    constexpr std::string_view src = R"(
        module m;
            int ub[$];
            int qb[$:2];
            int qq[$][$:2];
            int pp[$][$];
            int u[$] = '{1, 2, 3, 4, 5};
            initial begin
                ub = u; ub.push_back(6); ub.push_front(0);
                qb = '{1, 2, 3};
                qb.push_back(4); qb.delete(); qb.push_back(1);
                $display("%0d %0d", ub.size(), qb.size());
                qq.push_back(u);
                $display("push %0d", qq[0].size());
                qq[0] = u;
                $display("elem %0d", qq[0].size());
                pp.push_back(u);
                qq = pp;
                $display("whole %0d %0d", qq.size(), qq[0].size());
            end
        endmodule
    )";
    const Captured c = run_capture_both(src);
    CHECK(c.out == "7 1\npush 3\nelem 3\nwhole 1 3\n");
    // qb = '{1,2,3} fits and push onto a one-element queue fits, so only the
    // nested truncations (push, element assignment, copy of pp) and qb.push_back(4)
    // onto the full queue report.
    CHECK(count_of_text(c.err, "bounded queue") == 4);
}

// A bounded formal truncates the actual it is passed (LRM 13.5: input copy-in is an
// assignment). No call site is in scope in the callee prologue, so the report points at
// the subroutine.
TEST_CASE("a bounded input formal keeps the first N+1 elements of its actual") {
    constexpr std::string_view src = R"(
        module m;
            int u[$] = '{1, 2, 3, 4, 5};
            function automatic int take(input int q[$:2]);
                return q.size() * 10 + q[2];
            endfunction
            initial $display("%0d", take(u));
        endmodule
    )";
    const Captured c = run_capture_both(src);
    CHECK(c.out == "33\n");
    CHECK(count_of_text(c.err, "argument 1' overflows") == 1);
}

// A `ref` formal aliases the variable, so the VARIABLE's bound governs every write through
// it, though slang gives the formal an unbounded type (LRM 13.5.2; docs/LRM_NOTES.md, note
// 6). The bound travels beside the reference, also through a ref passed on. Oracle: none
// (iverilog cannot pass a queue by ref); expectations follow note 6 and the blocking rows
// of "a bounded queue keeps its first N+1 elements on every write path".
TEST_CASE("a ref formal bound to a bounded queue enforces the actual's bound") {
    constexpr std::string_view src = R"(
        module m;
            typedef int iq_t[$];
            int qb[$:2];
            int qu[$];
            typedef struct { int pad; int q[$:1]; } s_t;
            s_t st;
            task automatic fill(ref iq_t q);
                q.push_back(1); q.push_back(2); q.push_back(3); q.push_back(4);
            endtask
            function automatic void pf(ref iq_t q);
                q.push_front(9);
            endfunction
            task automatic outer(ref iq_t q);
                fill(q);
            endtask
            task automatic whole(ref iq_t q, input iq_t src);
                q = src;
            endtask
            initial begin
                iq_t src = '{5, 6, 7, 8, 9};
                fill(qb);
                $display("push %0d %0d %0d %0d", qb.size(), qb[0], qb[1], qb[2]);
                pf(qb);
                $display("front %0d %0d %0d %0d", qb.size(), qb[0], qb[1], qb[2]);
                qb.delete();
                outer(qb);
                $display("passed on %0d", qb.size());
                qb.delete();
                whole(qb, src);
                $display("whole %0d %0d", qb.size(), qb[2]);
                fill(qu);
                $display("unbounded %0d", qu.size());
                fill(st.q);
                $display("member %0d", st.q.size());
            end
        endmodule
    )";
    const Captured c = run_capture_both(src);
    CHECK(c.out ==
          "push 3 1 2 3\n"
          "front 3 9 1 2\n"
          "passed on 3\n"
          "whole 3 7\n"
          "unbounded 4\n"
          "member 2\n");
    // push_back(4) overflows once in each of: fill(qb), outer(qb); push_front once;
    // whole once; the member (bound 1 holds 2) overflows on pushes 3 and 4: six in all.
    CHECK(count_of_text(c.err, "warning: bounded queue") == 6);
}

// A declaration initializer that slang folds to a constant longer than the bound truncates
// and reports ONE overflow with the whole literal's count, for the pattern and the
// concatenation spelling alike. Oracle: iverilog 13 truncates the pattern to 1 2 3 and warns once.
TEST_CASE("a folded initializer longer than a bounded queue warns once and truncates") {
    constexpr std::string_view src = R"(
        module m;
            int qb[$:2] = '{1, 2, 3, 4, 5};
            int qc[$:2] = {1, 2, 3, 4, 5};
            initial $display("%0d %0d %0d %0d", qb.size(), qb[2], qc.size(), qc[2]);
        endmodule
    )";
    const Captured c = run_capture_both(src);
    CHECK(c.out == "3 3 3 3\n");
    CHECK(count_of_text(c.err, "5 elements do not fit, it holds at most 3 ([$:2])") == 2);
    CHECK(count_of_text(c.err, "warning: bounded queue") == 2);
}

// A bounded queue class property passed by `ref` keeps its bound: the call site takes it
// from the property's declared type, as for any other place (note 6).
TEST_CASE("a ref formal bound to a bounded queue class property enforces the property's bound") {
    constexpr std::string_view src = R"(
        class C;
            int q[$:2];
            int u[$];
        endclass
        module m;
            typedef int iq_t[$];
            task automatic fill(ref iq_t x);
                x.push_back(1); x.push_back(2); x.push_back(3); x.push_back(4);
            endtask
            C c;
            initial begin
                c = new;
                fill(c.q);
                fill(c.u);
                $display("%0d %0d", c.q.size(), c.u.size());
            end
        endmodule
    )";
    const Captured r = run_capture_both(src);
    CHECK(r.out == "3 4\n");
    CHECK(count_of_text(r.err, "warning: bounded queue") == 1);
}

// A queue slice `q[a:b]` read as a value (LRM 7.10.1): an x or z bit in either bound yields the
// empty queue, and a bound compares by its own signedness and width (11.8.3), so an unsigned
// `bit [7:0]` holding 200 is 200 (b > $ is `q[a:$]`), not -56, and a `byte` holding -2 is below 0
// (`q[a:b]` with a < 0 is `q[0:b]`). The indexed forms follow from 11.5.1. iverilog 13 gets the
// first two wrong (an x bound gives 4 elements, the unsigned bound 0), so the cases are derived
// from the clauses.
TEST_CASE("queue slice read: x/z bound is empty and a bound keeps its own signedness") {
    constexpr std::string_view src = R"(
        module m;
            int q[$] = '{0, 1, 2, 3, 4, 5, 6, 7};
            int r[$];
            integer xi = 'x, zi = 'z;
            bit [7:0] two = 2, u = 200;
            byte sb = -2;
            bit [99:0] wbig = 100'd1 << 80;
            task automatic show;
                foreach (r[i]) $write("%0d ", r[i]);
                $display("n=%0d", r.size());
            endtask
            initial begin
                r = q[xi:3];      show;
                r = q[3:zi];      show;
                r = q[xi +: 2];   show;
                r = q[1 +: xi];   show;
                r = q[two:u];     show;
                r = q[sb:1];      show;
                r = q[u:two];     show;
                r = q[1 +: two];  show;
                r = q[u -: two];  show;
                r = q[two:wbig];  show;
                r = q[wbig:$];    show;
                r = {q[xi:3], 9}; show;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "n=0\n"
                              "n=0\n"
                              "n=0\n"
                              "n=0\n"
                              "2 3 4 5 6 7 n=6\n"
                              "0 1 n=2\n"
                              "n=0\n"
                              "1 2 n=2\n"
                              "n=0\n"
                              "2 3 4 5 6 7 n=6\n"
                              "n=0\n"
                              "9 n=1\n");
}

// A pop's result is a value like any other call's (LRM 7.10.2.4, 7.10.2.5): an element that is an
// array assigns to a whole array, a member or a slice (7.6).
TEST_CASE("a popped array assigns to a whole array, a member or a slice (LRM 7.6)") {
    constexpr std::string_view src = R"(
        module m;
            typedef int a4_t[4];
            typedef struct { int x; string s; } st_t;
            typedef st_t st2_t[2];
            typedef struct { int pre; a4_t m; int post; } w_t;
            a4_t fq[$], whole;
            int down[3:0];
            st2_t sq[$], pair;
            w_t w;
            int wide[8];
            int i;
            initial begin
                for (int k = 0; k < 6; k++) fq.push_back('{4*k, 4*k+1, 4*k+2, 4*k+3});
                whole = fq.pop_front();     $display("%0d %0d %0d", whole[0], whole[3], fq.size());
                whole = fq.pop_back();      $display("%0d %0d %0d", whole[0], whole[3], fq.size());
                w.pre = 100; w.post = 200;
                w.m = fq.pop_front();
                $display("%0d %0d %0d %0d %0d %0d", w.pre, w.m[0], w.m[1], w.m[2], w.m[3], w.post);
                i = 2;
                wide[i +: 4] = fq.pop_front();
                foreach (wide[k]) $write("%0d ", wide[k]);
                $display;
                wide[0:3] = fq.pop_front();
                foreach (wide[k]) $write("%0d ", wide[k]);
                $display;
                whole <= fq.pop_front();    $display("%0d %0d", whole[0], fq.size());
                #1                          $display("%0d %0d", whole[0], whole[3]);
                // Elements correspond left to right, not by index.
                fq.push_back('{0, 1, 2, 3});
                down = fq.pop_front();      $display("%0d %0d", down[3], down[0]);
                // An empty queue pops the element default (LRM 7.10.2.4).
                whole = fq.pop_front();     $display("%0d %0d %0d", whole[0], whole[3], fq.size());
                sq.push_back('{'{1, "a"}, '{2, "b"}});
                pair = sq.pop_front();
                $display("%0d %s %0d %s %0d", pair[0].x, pair[0].s, pair[1].x, pair[1].s, sq.size());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 3 5\n20 23 4\n100 4 5 6 7 200\n0 0 8 9 10 11 0 0 \n"
                              "12 13 14 15 10 11 0 0 \n20 0\n16 19\n0 3\n0 0 0\n1 a 2 b 0\n");
}

// A system call's result is not cast on its way into an array, so a cast that reshapes a popped
// array (LRM 6.24.3) has to reshape it or be rejected, never be dropped.
TEST_CASE("a cast of a popped array is not dropped (LRM 6.24.3)") {
    for (const char* assign : { "w = a_t'(q.pop_front());",
                                "w <= a_t'(q.pop_front()); #1;",
                                "wide[i +: 2] = a_t'(q.pop_front()); w = wide;" }) {
        CAPTURE(assign);
        const std::string src = std::string("module m; typedef byte b_t[4]; typedef shortint a_t[2];\n"
                                            " b_t q[$]; a_t w; shortint wide[2]; int i;\n"
                                            " initial begin q.push_back('{1, 2, 3, 4}); ") +
                                assign + " $display(\"%h %h\", w[0], w[1]); end endmodule";
        const LowerResult r   = lower_text(src);
        if (r.ok) {
            CHECK(run_capture(src) == "0102 0304\n");
        }
    }
}
