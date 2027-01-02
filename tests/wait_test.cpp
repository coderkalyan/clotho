#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <string_view>

#include "Lower.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a design that ends via $finish and return its stdout. The simulation
// gets a process of its own (Subprocess.h explains why $finish cannot share
// the runner's); lowering here as well is what reports a broken source.
// Every wait test drives a free-running stimulus process that only stops at
// $finish, so this (not a plain drain) is the right harness.
std::string run_capture_finish(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return test::run_design_subprocess(source);
}

} // namespace

// A string condition is illegal (docs/lrm/17.md). Until Clotho rejects it (#504), it is true
// when the string is not empty, and a store that changes its characters re-tests it
// (tests/string_test.cpp has the rest). It was refused: a string store serviced no wait queue.
TEST_CASE("wait on a string condition resumes when the string becomes non-empty") {
    constexpr std::string_view src = R"(
        module m;
            string s = "";
            initial begin
                wait(s);
                $display("woke %0t", $time);
            end
            initial begin
                #2 s = "";
                #1 s = "go";
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "woke 3\n");
}

// -- wait on a CONTAINER class property (LRM 9.4.3) --------------------------
//
// The UVM blocker: uvm_queue#(T)::wait_until_not_empty (uvm_queue.svh:218) is
// `wait(queue.size() > 0)` on a `protected T queue[$]`. The value the condition
// reads is the container's CONTENTS, which no store classifies -- `q.size()` is
// computed, not stored -- so the notifier fires on MUTATION instead.
//
// That is sound only because `wait` is level-sensitive: it re-tests and parks
// again, so a fire that leaves the condition false costs one re-test. Every case
// below asserts the resume TIME, not merely that it resumed, because a mutation
// path whose notify is missing does not fail loudly -- it hangs, or resumes at
// whatever later mutation happens to fire. `@` over the same expression is
// refused (see the last case): a mutation is not a change in value.

// One case per mutation op of LRM 7.10 / 7.5 / 7.8, each timed so that removing
// that op's notify hangs the design rather than shifting a print. They share one
// design because the interesting content is the op, not the scaffolding: each
// waiter is forked before its own mutation and must resume in the step that
// mutation lands in.
TEST_CASE("every queue mutation op wakes a waiter on the property") {
    constexpr std::string_view src = R"(
        module m;
            class C; int q[$]; endclass
            C a, b, c, d, e, f, g;
            int x;
            initial begin
                a = new;
                fork begin wait(a.q.size() > 0); $display("push_back %0t", $time); end join_none
                #1 a.q.push_back(1);

                b = new;
                fork begin wait(b.q.size() > 0); $display("push_front %0t", $time); end join_none
                #1 b.q.push_front(1);

                c = new; c.q.push_back(1); c.q.push_back(2);
                fork begin wait(c.q.size() < 2); $display("pop_front %0t", $time); end join_none
                #1 x = c.q.pop_front();

                d = new; d.q.push_back(1); d.q.push_back(2);
                fork begin wait(d.q.size() < 2); $display("pop_back %0t", $time); end join_none
                #1 x = d.q.pop_back();

                e = new;
                fork begin wait(e.q.size() > 0); $display("insert %0t", $time); end join_none
                #1 e.q.insert(0, 7);

                f = new; f.q.push_back(1); f.q.push_back(2);
                fork begin wait(f.q.size() < 2); $display("delete_idx %0t", $time); end join_none
                #1 f.q.delete(0);

                g = new; g.q.push_back(1);
                fork begin wait(g.q.size() == 0); $display("delete_all %0t", $time); end join_none
                #1 g.q.delete();
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) ==
          "push_back 1\npush_front 2\npop_front 3\npop_back 4\ninsert 5\ndelete_idx 6\ndelete_all 7\n");
}

// A whole-container assignment replaces the contents wholesale (LRM 7.6).
TEST_CASE("assigning a whole queue into a class property wakes its waiter") {
    constexpr std::string_view src = R"(
        module m;
            class C; int q[$]; endclass
            C c;
            int src_q[$];
            initial begin
                c = new;
                src_q.push_back(9);
                fork begin wait(c.q.size() > 0); $display("assign %0t", $time); end join_none
                #1 c.q = src_q;
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "assign 1\n");
}

// Associative array (LRM 7.8): an element write CREATES an entry, so it must fire
// even when the stored value equals what an absent key would have read back --
// `a.num()` changed. `delete(key)` is the other half.
TEST_CASE("associative-array class property mutations wake their waiters") {
    constexpr std::string_view src = R"(
        module m;
            class C; int a[int]; endclass
            C x, y;
            initial begin
                x = new;
                fork begin wait(x.a.num() > 0); $display("write %0t", $time); end join_none
                #1 x.a[3] = 0;

                y = new; y.a[1] = 1;
                fork begin wait(y.a.num() == 0); $display("delete %0t", $time); end join_none
                #1 y.a.delete(1);
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "write 1\ndelete 2\n");
}

// A change made through a `ref` is visible at once (LRM 13.5.2), so the waiter resumes when the
// queue is changed, not when the task returns.
TEST_CASE("a queue class property mutated through a ref argument wakes its waiter") {
    constexpr std::string_view src = R"(
        module m;
            class C; int q[$]; endclass
            task automatic fill(ref int z[$]); z.push_back(1); #5; endtask
            C c;
            initial begin
                c = new;
                fork begin wait(c.q.size() > 0); $display("ref %0t", $time); end join_none
                #1 fill(c.q);
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "ref 1\n");
}

// -- wait on a SCALAR class property (LRM 9.4.3) -----------------------------
//
// The third rung: every property type whose value is one thing a single store can
// compare. A class / chandle / virtual interface handle (the value IS the handle,
// so a change is an identity change and `== null` is exactly what the condition
// tests), and real / shortreal (a 2-state IEEE-754 pattern, LRM 6.12 -- no x/z,
// so equality is the whole classification). A string is here too but compares
// CONTENT, not the handle; see its own cases below.
//
// Each case asserts the resume TIME rather than merely that it resumed, because a
// missing notify does not fail loudly -- it hangs, or resumes at whatever later
// store happens to fire.

// A chandle property (LRM 6.14). SystemVerilog gives no way to MAKE a non-null
// chandle without DPI, so what is asserted here is the half that is reachable:
// the property is notifiable (it lowers rather than being refused), an
// already-true condition falls through per LRM 9.4.3, and a null -> null store is
// not a change and does not satisfy a waiter parked on one. The DPI-fed
// transition is covered by the layout case in class_test.
TEST_CASE("wait on a chandle class property is notifiable and sees no false change") {
    constexpr std::string_view src = R"(
        module m;
            class C; chandle ch; int n; endclass
            C c;
            initial begin
                c = new;
                wait (c.ch == null);
                $display("null at %0t", $time);
                fork begin wait (c.ch != null); $display("BAD %0t", $time); end join_none
                #1 c.ch = c.ch;
                #1 c.n = 1;
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "null at 0\n");
}

// -- wait on SIGNAL-resident storage: static class properties and module-level
//    containers (LRM 9.4.3) ---------------------------------------------------
//
// A static class property and a module-level container live in module-signal
// storage, not in an object, so neither has the hidden per-object notifier the
// cases above park on. Their waiters park on the SIGNAL's own any-change bucket,
// and two independent defects each left that bucket dead:
//
//   1. The sensitivity walk resolved reads through sigmap_ alone, while a static
//      class property's signal is minted LAZILY at its first VALUE access
//      (declare_static_prop) -- eagerly only with an initializer, and for a
//      module-scope class only after every process body has lowered. A `wait`
//      whose condition was the property's first-lowered reference collected an
//      EMPTY event list: a silent permanent park that appeared and disappeared
//      with method declaration order. The walk now declares the signal itself.
//
//   2. A container mutation op (push_back, an assoc element write, new[n], ...)
//      is not a Store, so the store-side service bracket never saw it, and the
//      property notifier is null for a signal -- no wake at all. The mutation
//      sites now fire the signal's any-change bucket unconditionally, exactly as
//      the property notifier fires: `wait` re-tests, so an extra fire costs one
//      re-test while a missed one is a permanent park.
//
// This is what held every UVM phase open: uvm_objection.svh:805 parks the
// background drain process on `wait (m_scheduled_list.size() != 0)` -- a `local
// static uvm_objection_context_object m_scheduled_list[$]`, initializer-less, so
// its first-lowered reference was the wait itself -- and drop_objection's
// push_back (:707) was an unserviced mutation besides. The drain never ran,
// all_dropped never fired, and every test sat at the 9200s default timeout with
// report_phase never executing. Each case asserts the resume TIME: neither
// defect fails loudly, both hang.

// A change made through a `ref` to a whole container is visible at once (LRM 13.5.2).
TEST_CASE("a signal container mutated through a ref formal wakes its waiter") {
    constexpr std::string_view src = R"(
        module m;
            int q[$];
            int a[int];
            task automatic fill_q(ref int qq[$]);   qq.push_back(1); #1; endtask
            task automatic fill_a(ref int aa[int]); aa[5] = 9;       #1; endtask
            initial begin
                fork begin wait (q.size() != 0); $display("refq %0t", $time); end join_none
                fork begin wait (a.size() != 0); $display("refa %0t", $time); end join_none
                #10 fill_q(q);
                #10 fill_a(a);
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "refq 10\nrefa 21\n");
}

// A `ref string` formal's writes are compared, to wake waiters, only for a call whose actual is
// waited on, and appended in place for any other. Both calls run the same function.
TEST_CASE("a function writing a ref string serves a waited-on actual and another in one design") {
    constexpr std::string_view src = R"(
        module m;
            string waited, plain;
            function automatic void add(ref string s, input string tail);
                s = {s, tail};
            endfunction
            function automatic void twice(ref string s);
                s = {s, s};
            endfunction
            function automatic void put(ref string s);
                s.putc(0, "z");
            endfunction
            initial forever @(waited) $display("waited %0t %s", $time, waited);
            initial begin
                #1 add(waited, "ab");
                   add(plain, "cd");
                #1 twice(waited);
                   twice(plain);
                #1 add(waited, "");
                   put(waited);
                   put(plain);
                #1 put(waited);
                #1 $display("plain %s", plain);
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "waited 1 ab\nwaited 2 abab\nwaited 3 zbab\nplain zdcd\n");
}

// Passing an entry or element by `ref` changes nothing, so only a write through it, or the creation
// of an absent entry (LRM 7.8.7), has a waiting event control evaluate again.
TEST_CASE("passing an existing entry by ref evaluates a waiting event control only at the write") {
    constexpr std::string_view src = R"(
        module m;
            int q[$] = '{0, 0}; int aa[int]; int nest[int][int]; int n; int m;
            // Reading the count makes a write of it an operand change too, so it is never reset.
            function automatic int seen(int x); n++; return x; endfunction
            function automatic void keep(ref int r); endfunction
            always @(seen(q[1]) + seen(aa[1])) ;
            initial begin
                aa[0] = 0; aa[1] = 0;
                #1 m = n; keep(q[0]); $display("queue %0d", n - m);
                #1 m = n; keep(aa[0]); $display("entry %0d", n - m);
                #1 m = n; keep(aa[5]); $display("new entry %0d", n != m);
                nest[1][0] = 0;
                #1 keep(nest[1][5]);
            end
            initial begin wait (nest[1].num() == 2); $display("nested %0t", $time); end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "queue 0\nentry 0\nnew entry 1\nnested 4\n");
}

// -- Waits on fork-captured automatics (LRM 9.3.2 over 9.4.3) -----------------
//
// A fork-captured automatic is ONE variable shared by parent and children
// (9.3.2), and it lives in a GC capture box -- a one-field synthetic class --
// not in a signal (docs/design/processes.md). A `wait` reading one therefore
// collected no signal at all and parked on an empty event list: a silent
// permanent park, exactly the shape "lower: waits on static class properties and signal-resident containers" fixed for static properties. This
// is the defect that hung the UVM sequencer/driver rendezvous: the driver's
// m_safe_select_item parks on `wait (select_process != null)` where
// select_process is a task automatic a join_none watchdog writes
// (uvm_sequencer_param_base.svh:535), so `finish_item` never returned.
//
// The fix mints the box WITH a hidden change-notifier event (`$chg.$capture`)
// whenever some `wait` in the design reads the symbol, registered on the same
// store-path machinery a waited class property uses, and the wait parks on it.
// Each test asserts the rendezvous COMPLETES at the exact simulated time.

// A write through a `ref` formal is a write of the captured variable, visible at once (LRM 13.5.2).
TEST_CASE("a captured automatic written through a ref formal wakes its waiter") {
    constexpr std::string_view src = R"(
        module m;
            task automatic bump(ref int x); #5 x = 9; #1; endtask
            task automatic t;
                int flag = 0;
                fork begin bump(flag); end join_none
                wait (flag == 9);
                $display("woke %0d at %0t", flag, $time);
            endtask
            initial begin t(); $finish; end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "woke 9 at 5\n");
}

// A write through a `ref` to a container ELEMENT wakes the waiters of the container's signal at the
// write (LRM 9.4.2, 13.5.2): the element lvalue derived from the formal keeps the formal's wake thunk.
// Oracle: derived from the clauses (iverilog has no `ref` ports).
TEST_CASE("a write through a ref to a container element wakes its waiter at the write") {
    constexpr std::string_view src = R"(
        module m;
            int q[$] = '{0, 0};
            int d[] = new[2];
            string sq[$] = '{"a", "b"};
            int nq[$][$] = '{'{0}, '{0}};
            task automatic wq(ref int r[$]);     #1 r[1] = 5;  #1 r[1] = 0; endtask
            task automatic wd(ref int r[]);      #1 r[1] = 5;  endtask
            task automatic ws(ref string r[$]);  #1 r[1] = "z"; endtask
            task automatic wn(ref int r[$][$]);  #1 r[1].push_back(3); endtask
            initial begin wait (q[1] == 5); $display("q %0t", $time); wait (q[1] == 0); $display("q0 %0t", $time); end
            initial begin wait (d[1] == 5); $display("d %0t", $time); end
            initial begin wait (sq[1] == "z"); $display("s %0t", $time); end
            initial begin wait (nq[1].size() == 2); $display("n %0t", $time); end
            initial begin
                wq(q);
                wd(d);
                ws(sq);
                wn(nq);
                #2 $finish;
            end
        endmodule
    )";
    const std::string out = run_capture_finish(src);
    CHECK(out.find("q 1\n") != std::string::npos);
    CHECK(out.find("q0 2\n") != std::string::npos);
    CHECK(out.find("d 3\n") != std::string::npos);
    CHECK(out.find("s 4\n") != std::string::npos);
    CHECK(out.find("n 5\n") != std::string::npos);
}

// An element, entry or member is part of its variable (LRM 13.5.2: a write through the reference
// is a write of it), also where an associative array or a class object lies between them. Only what
// the write changes is an event (9.4.2): a neighbour's waiter stays, and so does a second write of
// the same value.
TEST_CASE("a write through a ref wakes what waits on the entry, element or member it changes") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { int x; } S;
            class C; int q[$]; int a[int]; S s[$]; endclass
            C c = new;
            int a[int];
            int aq[int][$];
            int n[5], other[4];
            always @(a[1]) n[0]++;
            always @(a[2]) other[0]++;
            always @(aq[1][0]) n[1]++;
            always @(aq[1][1]) other[1]++;
            always @(c.q[0]) n[2]++;
            always @(c.q[1]) other[2]++;
            always @(c.a[1]) n[3]++;
            always @(c.a[2]) other[3]++;
            always @(c.s[0].x) n[4]++;
            task automatic f(ref int r); #1 r = 5; #1 r = 5; #1 $display("%p %p", n, other); endtask
            initial begin
                S s;
                a[1] = 1; a[2] = 1; aq[1] = '{1, 1}; c.q = '{1, 1}; c.a[1] = 1; c.a[2] = 1;
                c.s = '{s};
                #1 n = '{0, 0, 0, 0, 0}; other = '{0, 0, 0, 0};
                f(a[1]);
                f(aq[1][0]);
                f(c.q[0]);
                f(c.a[1]);
                f(c.s[0].x);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "'{1, 0, 0, 0, 0} '{0, 0, 0, 0}\n"
                                     "'{1, 1, 0, 0, 0} '{0, 0, 0, 0}\n"
                                     "'{1, 1, 1, 0, 0} '{0, 0, 0, 0}\n"
                                     "'{1, 1, 1, 1, 0} '{0, 0, 0, 0}\n"
                                     "'{1, 1, 1, 1, 1} '{0, 0, 0, 0}\n");
}

// LRM 9.4.2, 13.5.2: a whole array assigned through a `ref` changes its elements.
TEST_CASE("a whole array assigned through a ref wakes a waiter on an element") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] x[2], a[2] = '{1, 2};
            int w;
            task automatic f(ref logic [7:0] r[2]); #1 r = a; #1 $display("%0d", w); endtask
            always @(x[0]) w++;
            initial begin #1 w = 0; f(x); $finish; end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "1\n");
}

// LRM 9.4.2, 13.5.2: passing an element by reference changes no other event control, and what the
// caller writes meanwhile is seen, however long the task holds the reference.
TEST_CASE("an event control sees changes while a task holds a ref to an element") {
    constexpr std::string_view src = R"(
        module m;
            int q[$] = '{1};
            int a[int];
            bit b;
            always @(b | 1'b0) $display("b %0t", $time);
            always @(q[0]) $display("q %0t", $time);
            task automatic hold(ref int r); #10; endtask
            initial begin a[1] = 1; fork hold(q[0]); hold(a[1]); join end
            initial begin #3 b = 1; #1 q[0] = 5; #1 $display("done %0t", $time); $finish; end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "b 3\nq 4\ndone 5\n");
}

// LRM 9.4.2, 21.4, 21.3.4.4: a memory load writes the words of the property of an object.
TEST_CASE("a memory load into a class property wakes a waiter on an element") {
    std::string src = R"(
        module m;
            class C; bit [7:0] a[2]; bit [7:0] f[2]; endclass
            C c = new;
            int fd, n, k;
            always @(c.a[0]) n++;
            always @(c.f[0]) k++;
            initial begin
                fd = $fopen("@STEM@.bin", "wb"); $fwrite(fd, "ab"); $fclose(fd);
                fd = $fopen("@STEM@.hex", "w"); $fwrite(fd, "04 05\n"); $fclose(fd);
                #1 $readmemh("@STEM@.hex", c.a);
                fd = $fopen("@STEM@.bin", "rb"); void'($fread(c.f, fd)); $fclose(fd);
                #1 $display("%0d %0d", n, k);
                $finish;
            end
        endmodule
    )";
    // generic_string(): a Windows path's backslashes would read as escapes in the literal.
    const std::string stem =
      (std::filesystem::temp_directory_path() / test::detail::unique_stem()).generic_string();
    for (size_t at; (at = src.find("@STEM@")) != std::string::npos;) {
        src.replace(at, 6, stem);
    }
    CHECK(run_capture_finish(src) == "1 1\n");
    std::remove((stem + ".bin").c_str());
    std::remove((stem + ".hex").c_str());
}

// `wait` on a container member reached through a virtual interface (LRM 9.4.3, 25.9): the
// condition is level-sensitive, so each waiter resumes in the time step whose write makes it
// true. Expected times are the write times below, per LRM 9.4.3; a write that leaves the
// condition false (a `pop_front` plus `push_back` keeps the size) must not wake a waiter.
TEST_CASE("wait on a container member through a virtual interface resumes at the write") {
    constexpr std::string_view src = R"(
        interface ifc;
            int q[$];
            int aa[int];
            string s;
            task put(int x); q.push_back(x); endtask
            modport mp(input q, import put);
        endinterface
        class D;
            virtual ifc v;
            task run();
                wait (v.aa.size() == 1); $display("class aa %0t", $time);
                wait (v.s.len() == 3);   $display("class s %0t", $time);
            endtask
        endclass
        module m;
            ifc i[2]();
            virtual ifc v = i[0];
            virtual ifc va[2] = '{i[0], i[1]};
            virtual ifc.mp vm = i[0];
            D d = new;
            initial begin wait (v.q.size() > 1); $display("module q %0t", $time); end
            initial begin wait (va[1].q.size()); $display("array q %0t", $time); end
            initial begin wait (vm.q.size() == 3); $display("modport q %0t", $time); end
            initial begin wait (va[1].q.size() == 2); $display("neg %0t", $time); end
            initial begin
                d.v = i[0];
                fork d.run(); join_none
                #1 v.q.push_back(1);
                #1 v.q.push_back(2);
                #1 d.v.aa[4] = 1;
                #1 i[0].s = "abc";
                #1 i[1].q.push_back(9);
                #1 vm.put(3);
                #1 va[1].q.pop_front(); va[1].q.push_back(7);
                #1 va[1].q.push_back(8);
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "module q 2\nclass aa 3\nclass s 4\narray q 5\nmodport q 6\nneg 8\n");
}

// A scalar handle re-pointed at run time: each write wakes the instance the handle names
// when it is made (LRM 25.9, 9.4.3), never the one it named before.
TEST_CASE("a container write through a re-pointed virtual interface wakes its current instance") {
    constexpr std::string_view src = R"(
        interface ifc; int q[$]; endinterface
        module m;
            ifc i[3]();
            virtual ifc v;
            initial begin wait (i[1].q.size() == 1); $display("i1 %0t", $time); end
            initial begin wait (i[2].q.size() == 2); $display("i2 %0t", $time); end
            initial begin
                #1 v = i[1]; v.q.push_back(1);
                #1 v = i[2]; v.q.push_back(1);
                #1 v.q <= '{1, 2};
                #1 $finish;
            end
        endmodule
    )";
    CHECK(run_capture_finish(src) == "i1 1\ni2 3\n");
}
